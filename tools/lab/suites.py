"""The list of test programs, how each one is run, and what counts as a pass."""
import re
import subprocess
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Callable

PASS, FAIL, SKIP = "PASS", "FAIL", "SKIP"


@dataclass
class Result:
    name: str
    state: str
    checks: int
    note: str
    seconds: float


@dataclass
class Suite:
    name: str
    target: str  # what has to be built first, see build.py
    command: list[str]  # paths relative to the target's folder, or absolute
    checks: int  # fewer than this is a failure: a test that stopped checking must not stay green
    judge: Callable[[str], tuple[int, int, bool]]  # output -> checks passed, checks failed, reached its end
    timeout: int = 60
    needs_exe: bool = False
    clip: Path | None = None  # a recording from the game, only on the PC that made it


class PassLines:
    """Programs that print one PASS or FAIL line per check, then a last line."""

    def __init__(self, end: str):
        self.end = end

    def __call__(self, output: str):
        lines = output.splitlines()
        passed = sum(bool(re.match(r"pass\b", line, re.I)) for line in lines)
        failed = sum(bool(re.match(r"fail\b", line, re.I)) for line in lines)
        return passed, failed, any(self.end in line for line in lines[-3:])


class Summary:
    """Programs that end with one line holding both numbers."""

    def __init__(self, pattern: str, first_is_total: bool = False):
        self.pattern, self.first_is_total = pattern, first_is_total

    def __call__(self, output: str):
        found = re.findall(self.pattern, output)
        if not found:
            return 0, 0, False
        first, failed = map(int, found[-1])
        return first - failed if self.first_is_total else first, failed, True


class Counts:
    """Programs that measure something and exit 0: each pattern must be there, its number at least 1."""

    def __init__(self, *patterns: str):
        self.patterns = patterns

    def __call__(self, output: str):
        found = [re.search(p, output) for p in self.patterns]
        good = sum(bool(m) and int(m[1]) > 0 for m in found)
        return good, len(found) - good, True


class Patterns:
    """verify_patterns.py always exits 0, so its report is read: the right exe, and no miss that isn't known."""

    def __init__(self, sha: str, missing: set[str], ambiguous: dict[str, int]):
        self.sha, self.missing, self.ambiguous = sha, missing, ambiguous

    def __call__(self, output: str):
        total = re.search(r"patterns found in SDK source: (\d+)", output)
        problems = re.search(r"length mismatch .*: (\d+)", output)
        if not (total and problems and "## Parser problems" in output and f"sha256: {self.sha}" in output):
            return 0, 0, False
        missing = re.search(r"## Missing.*?\n(.*?)## Ambiguous", output, re.S)
        bad = [n for n in re.findall(r"^- (\S+)", missing[1], re.M) if n not in self.missing]
        bad += [n for n, c in re.findall(r"^- (\S+) \(.*\): (\d+)\+? matches", output, re.M) if self.ambiguous.get(n) != int(c)]
        return int(total[1]), len(bad) + int(problems[1]), True


def first_failure(output: str) -> str:
    for line in output.splitlines():
        if re.match(r"\s*(FAIL\b|crash )", line):
            return line.strip()[:160]
    return ""


def run_process(command: list[str], folder: Path, timeout: int) -> tuple[int | None, str]:
    """Exit code (None after a timeout, the program and its children are ended) and everything it printed."""
    process = subprocess.Popen(command, cwd=folder, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    try:
        output, _ = process.communicate(timeout=timeout)
        code = process.returncode
    except subprocess.TimeoutExpired:
        subprocess.run(["taskkill", "/T", "/F", "/PID", str(process.pid)], capture_output=True)
        output, _ = process.communicate()
        code = None
    return code, output.decode("utf-8", "replace").replace("\r\n", "\n")


def run_suite(suite: Suite, folder: Path, logs: Path) -> Result:
    start = time.monotonic()
    program = folder / suite.command[0]
    try:
        code, output = run_process([str(program), *suite.command[1:]], folder, suite.timeout)
    except OSError as error:
        return Result(suite.name, FAIL, 0, f"didn't start: {error.strerror}", 0)
    seconds = time.monotonic() - start
    (logs / f"{suite.name}.log").write_text(output, encoding="utf-8")
    passed, failed, finished = suite.judge(output)
    detail = first_failure(output)

    if code is None:
        note = f"hung, ended after {suite.timeout} s"
    elif code & 0xFFFFFFFF >= 0xC0000000:
        note = f"crashed, {code & 0xFFFFFFFF:08X}"
    elif failed:
        note = f"{failed} failed: {detail}" if detail else f"{failed} failed"
    elif code != 0:
        note = f"exit code {code}. {detail}".strip()
    elif not finished:
        note = "stopped before its last line"
    elif passed < suite.checks:
        note = f"only {passed} checks ran, {suite.checks} expected"
    else:
        return Result(suite.name, PASS, passed, "", seconds)
    return Result(suite.name, FAIL, passed, note, seconds)


SPIN_CREATE = {"late": 5, "early": 5, "early-fails": 3, "inner-fails": 3, "reload": 4, "bad-pattern": 2, "wrong-build": 1}

# scenarios.cpp: name -> checks
SCENARIOS = {
    "first-press": 6, "moving-target": 2, "frame-rates": 4, "hand-on-mouse": 4, "target-dies": 6, "target-dies-no-switch": 5,
    "dead-skipped": 2, "no-target": 4, "head-read-fails": 8, "pause": 7, "level-change": 7, "panic-key": 5, "menu-opens": 6,
    "no-camera": 9, "stored-gain": 5, "stored-gain-wrong": 5, "stored-gain-old-build": 5, "stored-gain-garbage": 5,
    "scope-zoom": 3, "boxes": 7, "esp-pause": 4, "skeletons": 9, "tracers": 10,
}

# replay.py on parts of the recordings: name -> recording, first and last frame, arguments, checks
CLIP_1, CLIP_2, CLIP_3 = (f"2026-12-27_{time}.hmrec" for time in ("00-08-21-338", "00-11-16-020", "00-19-13-509"))
EXCERPTS = {
    "fast-turn": (CLIP_1, 2600, 3400, ["--mouse", "--aim", "often", "--locks", "2"], 35),
    "aim-in": (CLIP_2, 19300, 20260, ["--aim", "recorded"], 37),  # the user's own two presses with zoom, and two pauses
    "looks-down": (CLIP_2, 21100, 21460, [], 19),  # past 80 degrees, where the mod has no usable camera
    "restart": (CLIP_3, 100, 700, [], 24),  # pause, loading, a new scene with bones that can't be read
    "bones-come-back": (CLIP_3, 1500, 1800, [], 21),
}
# scores.py: name -> recording (none: the made-up one), arguments, checks
SCORES = {
    "made-up": (None, ["--presses", "7", "--faults"], 14),
    "fast-turn": (CLIP_1, ["--from", "2600", "--to", "3400", "--presses", "25", "--faults"], 14),
    "own-presses": (CLIP_2, ["--from", "19300", "--to", "20260", "--presses", "2", "--own", "2", "--deaths", "1"], 5),
}
# sight_test.py: name -> recording, checks
SIGHTS = {"1": (CLIP_1, 14), "2": (CLIP_2, 28), "3": (CLIP_3, 7)}
WHOLE_CLIPS = {"whole-1": (CLIP_1, 37), "whole-2": (CLIP_2, 37), "whole-3": (CLIP_3, 40)}

# Patterns that are known not to match 3.300.1.0 as they should, see docs/version-check.md. The mod uses none of them.
KNOWN_MISSING = {"ZWorldInventory_DestroyItem"}
KNOWN_AMBIGUOUS = {"ActiveGrid": 2, "BoolConditionListenerManager": 2, "AgentsStore": 2}


def replay_suites(python: str, tools: Path, clips: Path, whole_clips: bool) -> list[Suite]:
    def suite(name: str, clip: Path | str, arguments: list[str], checks: int, timeout: int, needed: Path | None) -> Suite:
        command = [python, "-I", str(tools / "lab/replay.py"), str(clip), "--program", "bench.exe", *arguments]
        return Suite(f"replay-{name}", "replay", command, checks, PassLines("ALL PASSED"), timeout, clip=needed)

    suites = [suite("made-up", "made_up.hmrec", ["--mouse", "--aim", "often", "--faults"], 45, 60, None)]
    for name, (clip, first, last, arguments, checks) in EXCERPTS.items():
        suites.append(suite(name, clips / clip, ["--from", str(first), "--to", str(last), *arguments], checks, 60, clips / clip))
    if whole_clips:
        suites += [suite(name, clips / clip, ["--aim", "often"], checks, 600, clips / clip) for name, (clip, checks) in WHOLE_CLIPS.items()]
    return suites


def score_suites(python: str, tools: Path, clips: Path) -> list[Suite]:
    return [Suite(f"scores-{name}", "replay", [python, "-I", str(tools / "lab/scores.py"), "--program", "bench.exe", "--clip",
                                               str(clips / clip) if clip else "made_up.hmrec", *arguments],
                  checks, PassLines("ALL PASSED"), 60, clip=clips / clip if clip else None)
            for name, (clip, arguments, checks) in SCORES.items()]


def all_suites(exe: str, exe_sha: str, sdk: str, python: str, tools: Path, clips: Path, whole_clips: bool = False) -> list[Suite]:
    spin = PassLines("PASSED (0 failed)")
    return [
        Suite("headbone", "headbone", ["test.exe"], 318, Summary(r"(\d+) checks passed, (\d+) failed")),
        Suite("spin-pose", "spin_pose", ["test.exe", exe], 68, spin, needs_exe=True),
        Suite("spin-hook", "spin_hook", ["test.exe", exe], 43, spin, needs_exe=True),
        *[Suite(f"spin-{name}", "spin_create", ["test.exe", exe, name], checks, spin, needs_exe=True)
          for name, checks in SPIN_CREATE.items()],
        Suite("recoil", "recoil", ["test.exe", exe], 63, PassLines("all passed"), needs_exe=True),
        Suite("tracers", "tracers", ["test.exe"], 9, PassLines("ALL PASS")),
        Suite("recorder", "recorder", [python, "-I", str(tools / "recorder/recording_test.py"), "test.exe", "recording.py"], 79,
              PassLines("ALL PASSED")),
        Suite("recorder-scene", "recorder_scene", [python, "-I", str(tools / "recorder/scene_test.py"), "bench.exe", "recording.py"], 68,
              PassLines("ALL PASSED")),
        Suite("menu", "menu", ["menu_preview.exe", "--test"], 126703, Summary(r"(\d+) checks, (\d+) failed", first_is_total=True)),
        Suite("patterns", "none", [python, "-I", str(tools / "verify_patterns.py"), exe, sdk], 267,
              Patterns(exe_sha, KNOWN_MISSING, KNOWN_AMBIGUOUS), 120, needs_exe=True),
        Suite("dll-faults", "bench", ["bench.exe", "AimAssist.dll", "300", "100", "faults"], 1,
              Counts(r"faults caught inside bone reads: (\d+)")),
        *[Suite(f"scene-{name}", "scenarios", ["bench.exe", "AimAssist.dll", name], checks, PassLines("ALL PASSED"))
          for name, checks in SCENARIOS.items()],
        Suite("pictures", "scenarios", [python, "-I", str(tools / "lab/pictures.py"), "--program", "bench.exe", "--out", "../pictures"], 12,
              PassLines("ALL PASSED"), 120),
        *replay_suites(python, tools, clips, whole_clips),
        *score_suites(python, tools, clips),
        Suite("glow", "glow", ["glow.exe", exe], 107, PassLines("ALL PASSED"), 120, needs_exe=True),
        *[Suite(f"sight-{name}", "sight", [python, "-I", str(tools / "glow/sight_test.py"), "test.exe", str(clips / clip)], checks,
                PassLines("ALL PASSED"), clip=clips / clip) for name, (clip, checks) in SIGHTS.items()],
    ]
