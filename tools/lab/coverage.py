"""Coverage: which lines of the mod does no test run?

    coverage.bat                      every suite, then the report
    coverage.bat --only recoil menu   some suites: what the others run is listed as never run
    coverage.bat --sdk <SDK clone> --exe <copy of HITMAN3.exe> --recorder <checkout with Mods/Recorder>

The lab's own suites, on programs built for this: no optimising, so every line keeps its own code, and counters put in by the
coverage tool that comes with Visual Studio. Everything is in tools/lab/out/coverage, the plain lab isn't touched.
Exit code: 0 every suite passed and gave data, 1 one didn't, 2 something couldn't run.
"""
import argparse
import ctypes
import dataclasses
import shutil
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build import TOOLS, BuildError, Builder, Missing, compiler_environment, git
from coverage_report import Line, Source, State, best, mod_section, read_lines
from lab import CLIPS, EXE, EXE_SHA, OUT, RECORDER, SDK, WORKERS, copy_recorder, copy_source, exe_problem, fresh, line, run_all
from suites import FAIL, PASS, SKIP, Result, Suite, all_suites

CONSOLE = Path(r"C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\Extensions\Microsoft\CodeCoverage.Console"
               r"\Microsoft.CodeCoverage.Console.exe")
# Dynamic instrumentation is off on purpose: it leaves out some lambdas without a word, and it crashes the spin-hook test.
SETTINGS = """<?xml version="1.0" encoding="utf-8"?>
<Configuration><CodeCoverage>
  <ModulePaths><Include>
    <ModulePath>.*\\\\(AimAssist|Recorder)\\.dll$</ModulePath><ModulePath>.*\\\\(test|menu_preview)\\.exe$</ModulePath>
  </Include></ModulePaths>
  <EnableStaticNativeInstrumentation>True</EnableStaticNativeInstrumentation>
  <EnableDynamicNativeInstrumentation>False</EnableDynamicNativeInstrumentation>
  <EnableStaticManagedInstrumentation>False</EnableStaticManagedInstrumentation>
  <EnableDynamicManagedInstrumentation>False</EnableDynamicManagedInstrumentation>
</CodeCoverage></Configuration>
"""
STAND_INS = {"bench": "mod", "scenarios": "mod", "replay": "mod", "mod_menu": "mod", "glow": "mod",
             "recorder_scene": "recorder_mod"}  # these run a DLL, which another target builds
BINARIES = {"mod": "AimAssist.dll", "recorder_mod": "Recorder.dll", "menu": "menu_preview.exe"}  # the rest: test.exe
NO_MOD_CODE = {"none"}  # targets of suites that run none of the measured code
OPTIMISING = {"/O2", "/Ob1", "/Ob2", "/GL", "/LTCG", "/OPT:REF", "/OPT:ICF", "/INCREMENTAL"}
LINKING = ["/DEBUG", "/PROFILE", "/OPT:NOREF", "/OPT:NOICF"]  # /PROFILE: the tool needs it. Unused and equal functions stay
SLOWER = 5  # times a suite's usual timeout


class CoverageBuilder(Builder):
    """The mod's code without optimising and with counters. The stand-in game around the DLLs is built as always, without any."""

    def __init__(self, *arguments, **options):
        super().__init__(*arguments, **options)
        if not CONSOLE.exists():
            raise Missing("no Microsoft.CodeCoverage.Console in this Visual Studio")
        self.settings = self.out / "settings.xml"
        self.settings.write_text(SETTINGS, encoding="utf-8")

    def run(self, folder: Path, program: str, *arguments) -> str:
        arguments = list(map(str, arguments))
        if folder.name not in {*STAND_INS, "glow_host"} and program in ("cl.exe", "link.exe"):
            arguments = [a for a in arguments if a not in OPTIMISING]
            if program == "cl.exe":
                arguments = ["/Od", "/Ob0", "/Zi", *arguments]
            if program == "link.exe" or "/link" in arguments:
                arguments += LINKING
        return super().run(folder, program, *arguments)

    def add_counters(self, folder: Path):
        self.run(folder, str(CONSOLE), "instrument", "--nologo", "-s", self.settings, BINARIES.get(folder.name, "test.exe"))

    def copy_counter_runtime(self, folder: Path):
        for path in self.need(STAND_INS[folder.name]).glob("static_covrun*.dll"):
            shutil.copy2(path, folder)

    def build_mod(self, folder: Path):
        super().build_mod(folder)
        self.add_counters(folder)

    def build_recorder_mod(self, folder: Path):
        super().build_recorder_mod(folder)
        self.add_counters(folder)

    def build_test(self, folder: Path, *arguments):
        super().build_test(folder, *arguments)
        self.add_counters(folder)

    def build_menu(self, folder: Path):
        super().build_menu(folder)
        self.add_counters(folder)

    def build_stand_in(self, folder: Path, source: Path, real_imgui: bool = False):
        super().build_stand_in(folder, source, real_imgui)
        self.copy_counter_runtime(folder)

    def build_glow(self, folder: Path):
        super().build_glow(folder)
        self.copy_counter_runtime(folder)

    def build_recorder_scene(self, folder: Path):
        super().build_recorder_scene(folder)
        self.copy_counter_runtime(folder)


@dataclass
class Run:
    """One suite under coverage."""
    suite: Suite
    result: Result
    data: Path
    has_data: bool

    @property
    def program(self) -> str:
        """The target that built the measured file."""
        return STAND_INS.get(self.suite.target, self.suite.target)

    @property
    def problem(self) -> str:
        if self.result.state != PASS:
            return self.result.note
        return "" if self.has_data else "passed, but gave no data"


def merge(builder: CoverageBuilder, program: str, data: list[Path], name: str) -> dict[Line, State]:
    """The tool adds up several runs of one program block by block, so two halves of a line make a whole one."""
    folder = builder.out / "data"
    builder.run(folder, str(CONSOLE), "merge", "--nologo", "-f", "xml", "-o", f"{name}.xml", *data)
    return read_lines(folder / f"{name}.xml", BINARIES.get(program, "test.exe"), builder.source)


def merge_program(builder: CoverageBuilder, program: str, runs: list[Run]) -> dict[Line, State]:
    return merge(builder, program, [run.data for run in runs], f"all-{program}") if runs else {}


def measure(suites: list[Suite], builder: CoverageBuilder, no_exe: str, show) -> list[Run]:
    data = fresh(builder.out / "data")

    def under_coverage(suite: Suite) -> Suite:
        # Never the full path: without arguments the tool takes it for a whole command line and splits it at a space.
        program = suite.command[0] if Path(suite.command[0]).is_absolute() else f".\\{suite.command[0]}"
        collect = [str(CONSOLE), "collect", "--nologo", "-dco", "-s", str(builder.settings), "-f", "coverage", "-o", str(data / f"{suite.name}.coverage")]
        return dataclasses.replace(suite, command=[*collect, program, *suite.command[1:]], timeout=suite.timeout * SLOWER)

    def check(suite: Suite, result: Result) -> Run:
        run = Run(suite, result, data / f"{suite.name}.coverage", False)
        if run.data.exists():
            lines = merge(builder, run.program, [run.data], suite.name)
            run.has_data = any(state != State.NO for state in lines.values())
        return run

    results = run_all([under_coverage(s) for s in suites], builder, fresh(builder.out / "logs"), no_exe, show)
    with ThreadPoolExecutor(WORKERS) as pool:
        return list(pool.map(check, suites, results))


def without_coverage(runs: list[Run], builder: CoverageBuilder, no_exe: str) -> dict[str, str]:
    """Runs the failed suites once more in a plain build, to tell a broken mod from a suite that doesn't stand being measured."""
    failed = [run.suite for run in runs if run.result.state == FAIL]
    if not failed:
        return {}
    folder = fresh(builder.out / "plain")
    plain = Builder(builder.sdk, builder.source, folder, builder.environment)
    return {r.name: "**fails only under coverage**" if r.state == PASS else f"fails without coverage too ({r.note})"
            for r in run_all(failed, plain, fresh(folder / "logs"), no_exe)}


def source_files(source: Path) -> tuple[list[str], list[str]]:
    """AimAssist's files and the recorder's, relative to the copied source."""
    files = sorted(p.relative_to(source).as_posix() for p in source.rglob("*") if p.suffix in (".cpp", ".h"))
    recorder = [f for f in files if f.startswith("Recorder/")]
    return [f for f in files if f not in recorder], recorder


def write_report(path: Path, facts: dict[str, str], runs: list[Run], builder: CoverageBuilder, plain: dict[str, str], left_out: list[str]) -> bool:
    good = [run for run in runs if not run.problem]
    programs = sorted({run.program for run in good})
    lines = {program: merge_program(builder, program, [run for run in good if run.program == program]) for program in programs}
    bad = [run for run in runs if run.problem]
    text = [f"# Coverage: {'INCOMPLETE' if bad or left_out else 'every suite measured'}", "", *[f"- {key}: {value}" for key, value in facts.items()], "",
            "A line that ran wasn't necessarily checked. \"Partly\" is not counted as run.", "",
            "Blind spot: after a bad memory read that is caught, the lines right behind it can show as run although they weren't.", ""]
    if bad:
        text += ["**These suites failed or gave no data. What only they run is listed as never run:**", "",
                 *[f"- {run.result.name}: {run.problem}. {plain.get(run.result.name, '')}".rstrip() for run in bad], ""]
    if left_out:
        text += [f"**Not run (--only): {', '.join(left_out)}.** What only they run is listed as never run.", ""]
    text += ["Not measured on purpose: `patterns` (runs none of the mod's code), the benchmark, and the stand-in game."]

    mod_files, recorder_files = source_files(builder.source)
    source, complete = Source(builder.source), not bad and not left_out
    dlls = {"mod", "recorder_mod"}
    tests = best([lines[program] for program in programs if program not in dlls | {"recorder"}])
    text += mod_section("AimAssist", lines.get("mod", {}), tests, source, mod_files, complete)
    text += mod_section("Recorder", lines.get("recorder_mod", {}), lines.get("recorder", {}), source, recorder_files, complete)
    path.write_text("\n".join(text) + "\n", encoding="utf-8")
    return complete


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--sdk", type=Path, default=Path(SDK), help="SDK clone, built at least once")
    parser.add_argument("--exe", type=Path, default=Path(EXE), help="copy of HITMAN3.exe 3.300.1.0")
    parser.add_argument("--recorder", type=Path, default=Path(RECORDER), help="checkout with Mods/Recorder")
    parser.add_argument("--only", nargs="+", metavar="SUITE", help="only these suites")
    arguments = parser.parse_args()
    sdk, exe = arguments.sdk.resolve(), arguments.exe.resolve()
    ctypes.windll.kernel32.SetErrorMode(3)  # inherited: a crashing test ends instead of opening a window

    start = time.monotonic()
    every = [s for s in all_suites(str(exe), EXE_SHA, str(sdk), sys.executable, TOOLS, Path(CLIPS)) if s.target not in NO_MOD_CODE]
    suites = [s for s in every if not arguments.only or s.name in arguments.only]
    if arguments.only and len(suites) != len(set(arguments.only)):
        parser.error(f"no such suite. There is: {', '.join(s.name for s in every)}")

    top = fresh(OUT / "coverage")
    facts = {"Mod": copy_source(sdk, top / "src"), "Recorder": copy_recorder(arguments.recorder, top / "src/Recorder"),
             "Tests": git(TOOLS, "rev-parse", "--short=8", "HEAD") + (" with uncommitted changes" if git(TOOLS, "status", "--porcelain", "--", str(TOOLS)) else "")}
    print(f"Measuring {facts['Mod']}, recorder {facts['Recorder']}\n", flush=True)
    try:
        builder = CoverageBuilder(sdk, top / "src", top, compiler_environment())
    except Missing as error:
        print(f"Nothing could run: {error}")
        return 2
    no_exe = exe_problem(exe)
    runs = measure(suites, builder, no_exe, lambda result: print(line(result), flush=True))
    plain = without_coverage(runs, builder, no_exe)
    facts["Time"] = f"{time.strftime('%Y-%m-%d %H:%M')}, {time.monotonic() - start:.0f} s"
    report = top / "report.md"
    complete = write_report(report, facts, runs, builder, plain, [s.name for s in every if s not in suites])

    for run in runs:
        if run.problem:
            print(f"NOT MEASURED  {run.result.name}: {run.problem}. {plain.get(run.result.name, '').strip('*')}")
    print(f"\n{'Every suite measured' if complete else 'INCOMPLETE'}, {time.monotonic() - start:.0f} s. Report: {report}")
    if any(run.problem and run.result.state != SKIP for run in runs):
        return 1
    return 2 if any(run.result.state == SKIP for run in runs) else 0


if __name__ == "__main__":
    raise SystemExit(main())
