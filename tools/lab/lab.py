"""The test lab: builds the mod and every test program, runs them all, prints one table.

    run.bat                      everything, then the benchmark against the build in the game folder
    run.bat --base <commit>      benchmark against another commit
    run.bat --only recoil menu   some suites, no benchmark unless it is named
    run.bat --whole-clips        also replay every recording from start to end, a few minutes
    run.bat --sdk <SDK clone> --exe <copy of HITMAN3.exe> --recorder <checkout with Mods/Recorder> --clips <folder with recordings>

Exit code: 0 all passed, 1 something failed, 2 nothing failed but something was skipped. The report and every program's
output are in tools/lab/out. A green run doesn't replace the in-game test.
"""
import argparse
import ctypes
import hashlib
import shutil
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build import REPO, TOOLS, BuildError, Builder, Missing, compiler_environment, git
import benchmark
from suites import FAIL, PASS, SKIP, Result, Suite, all_suites, run_suite

OUT = Path(__file__).resolve().parent / "out"
SDK = r"C:\Users\superCookie\projects\hitman-aim\ZHMModSDK"  # on branch hitman-hack, see sdk/README.md
RECORDER = str(REPO)
EXE = r"C:\Users\superCookie\projects\hitman-aim\re-work\HITMAN3.exe"
EXE_SHA = "2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F"
CLIPS = r"C:\Users\superCookie\projects\hitman-aim\recordings"
WORKERS = 4  # each compiler run uses up to 4 cores of its own


def exe_problem(exe: Path) -> str:
    if not exe.exists():
        return "no copy of HITMAN3.exe"
    with open(exe, "rb") as file:
        sha = hashlib.file_digest(file, "sha256").hexdigest().upper()
    return "" if sha == EXE_SHA else "HITMAN3.exe is not 3.300.1.0"


def copy_source(sdk: Path, folder: Path) -> str:
    """Copies the mod's source and says which commit it is."""
    shutil.copytree(REPO / "Mods/AimAssist/Src", folder)
    changed = git(REPO, "status", "--porcelain", "--", "Mods/AimAssist") or git(sdk, "status", "--porcelain", "--", "ZHMModSDK")
    name = f"{git(REPO, 'branch', '--show-current') or 'no branch'} {git(REPO, 'rev-parse', '--short=8', 'HEAD')}"
    return name + (" with uncommitted changes" if changed else "")


def copy_recorder(clone: Path, folder: Path) -> str:
    """Adds the recorder's source and its reader to the copy, and says which commit it is."""
    if not (clone / "Mods/Recorder/Src").exists():
        return f"none in {clone}"
    shutil.copytree(clone / "Mods/Recorder/Src", folder)
    shutil.copy2(TOOLS / "lab/recording.py", folder)
    changed = git(clone, "status", "--porcelain", "--", "Mods/Recorder")
    return f"{git(clone, 'branch', '--show-current') or 'no branch'} {git(clone, 'rev-parse', '--short=8', 'HEAD')}" + (
        " with uncommitted changes" if changed else "")


def copy_glow(folder: Path):
    shutil.copytree(REPO / "Mods/GlowProbe/Src", folder)


def run_all(suites: list[Suite], builder: Builder, logs: Path, no_exe: str, show=lambda result: None) -> list[Result]:
    def run(suite: Suite) -> Result:
        if suite.needs_exe and no_exe:
            result = Result(suite.name, SKIP, 0, no_exe, 0)
        elif suite.clip and not suite.clip.exists():
            result = Result(suite.name, SKIP, 0, f"no recording {suite.clip.name}", 0)
        else:
            try:
                result = run_suite(suite, builder.need(suite.target), logs)
            except Missing as error:
                result = Result(suite.name, SKIP, 0, str(error), 0)
            except BuildError as error:
                result = Result(suite.name, FAIL, 0, f"didn't build: {error}", 0)
        show(result)
        return result

    with ThreadPoolExecutor(WORKERS) as pool:
        return list(pool.map(run, suites))


def verdict(results: list[Result]) -> tuple[str, int]:
    count = {state: sum(r.state == state for r in results) for state in (PASS, FAIL, SKIP)}
    if count[FAIL] or not results:
        return f"FAILED: {count[FAIL]} of {len(results)} failed, {count[SKIP]} skipped", 1
    if count[SKIP]:
        return f"INCOMPLETE: {count[PASS]} passed, {count[SKIP]} couldn't run", 2
    return f"ALL {count[PASS]} PASSED", 0


def line(result: Result) -> str:
    return f"{result.state}  {result.name:<27} {result.checks:>7} checks {result.seconds:>6.1f} s  {result.note}".rstrip()


def write_report(path: Path, facts: dict[str, str], results: list[Result], extra: str = ""):
    text = [f"# Test lab: {verdict(results)[0]}", "", *[f"- {key}: {value}" for key, value in facts.items()], "",
            "| Suite | Result | Checks | Seconds | Note |", "|---|---|---|---|---|"]
    text += [f"| {r.name} | {r.state} | {r.checks} | {r.seconds:.1f} | {r.note.replace('|', '/')} |" for r in results]
    path.write_text("\n".join(text) + "\n" + extra, encoding="utf-8")


def fresh(folder: Path) -> Path:
    if folder.exists():
        shutil.rmtree(folder)
    folder.mkdir(parents=True)
    return folder


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--sdk", type=Path, default=Path(SDK), help="SDK clone, built at least once")
    parser.add_argument("--exe", type=Path, default=Path(EXE), help="copy of HITMAN3.exe 3.300.1.0")
    parser.add_argument("--recorder", type=Path, default=Path(RECORDER), help="checkout with Mods/Recorder")
    parser.add_argument("--clips", type=Path, default=Path(CLIPS), help="folder with the recordings from the game")
    parser.add_argument("--whole-clips", action="store_true", help="replay them from start to end too")
    parser.add_argument("--base", default=benchmark.BASE, help="commit the benchmark compares with")
    parser.add_argument("--only", nargs="+", metavar="SUITE", help="only these suites")
    arguments = parser.parse_args()
    sdk, exe = arguments.sdk.resolve(), arguments.exe.resolve()
    ctypes.windll.kernel32.SetErrorMode(3)  # inherited: a crashing test ends instead of opening a window

    start = time.monotonic()
    suites = all_suites(str(exe), EXE_SHA, str(sdk), sys.executable, TOOLS, arguments.clips.resolve(), arguments.whole_clips)
    if arguments.only:
        unknown = set(arguments.only) - {s.name for s in suites} - {"benchmark"}
        if unknown:
            parser.error(f"no suite {', '.join(sorted(unknown))}. There is: {', '.join(s.name for s in suites)}, benchmark")
        suites = [s for s in suites if s.name in arguments.only]

    run = fresh(OUT / "run")
    logs = fresh(run / "logs")
    facts = {"Mod": copy_source(sdk, run / "src"), "Recorder": copy_recorder(arguments.recorder, run / "src/Recorder"), "Tests": git(TOOLS, "rev-parse", "--short=8", "HEAD") +
             (" with uncommitted changes" if git(TOOLS, "status", "--porcelain", "--", str(TOOLS)) else "")}
    copy_glow(run / "src/GlowProbe")
    print(f"Testing {facts['Mod']}, recorder {facts['Recorder']}\n", flush=True)
    show = lambda result: print(line(result), flush=True)
    table = ""
    try:
        environment = compiler_environment()
        builder = Builder(sdk, run / "src", run, environment)
        wanted = not arguments.only or "benchmark" in arguments.only
        with ThreadPoolExecutor(1) as pool:
            base = pool.submit(benchmark.build_commit, sdk, arguments.base, run / "base", environment) if wanted else None
            results = run_all(suites, builder, logs, exe_problem(exe), show)
            if wanted:  # measured last, with nothing else running
                result, table = benchmark.against_commit(builder, facts["Mod"], arguments.base, base, logs)
                show(result)
                results.append(result)
    except Missing as error:
        results = [Result(s.name, SKIP, 0, str(error), 0) for s in suites]
        print(f"Nothing could run: {error}")

    text, code = verdict(results)
    facts["Time"] = f"{time.strftime('%Y-%m-%d %H:%M')}, {time.monotonic() - start:.0f} s"
    write_report(run / "report.md", facts, results, table)
    print(f"{table}\n{text}\nReport: {run / 'report.md'}")
    return code


if __name__ == "__main__":
    raise SystemExit(main())
