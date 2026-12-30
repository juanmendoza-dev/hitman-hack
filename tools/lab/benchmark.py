"""Compares the cost per frame of two builds of the mod: a commit and the worktree as it is now.

    python -I tools/lab/benchmark.py [--base <commit>] [--rounds 5]

Both are built the same way, each with the stand-in made from its own source. They take turns, and the base runs twice per
round: how far it is from itself is the noise. Slower is a warning, never a failure. A build that doesn't compile, crash or
lose the target is one. Run it with nothing else going on.
"""
import argparse
import re
import shutil
import subprocess
import sys
import tarfile
import time
from concurrent.futures import Future, ThreadPoolExecutor
from pathlib import Path
from statistics import median

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build import REPO, BuildError, Builder, Missing, compiler_environment
from suites import FAIL, PASS, SKIP, Result, run_process

BASE = "311ac38b"  # the build in the game folder since 2026-12-22, see PROJECT.md entry 49
ROUNDS, NPCS, FRAMES = 5, 300, 50
SLOWER, SMALLEST = 0.05, 2.0  # a difference under 5% or 2 microseconds isn't mentioned: two equal builds can be 1.5 apart


def extract(commit: str, path: str, folder: Path) -> bool:
    """Puts that part of the commit into the folder. False when the commit doesn't have it."""
    archive = folder / "source.tar"
    if subprocess.run(["git", "-C", str(REPO), "archive", "-o", str(archive), commit, path], capture_output=True).returncode:
        return False
    with tarfile.open(archive) as tar:
        tar.extractall(folder, filter="data")
    return True


def commit_builder(sdk: Path, commit: str, folder: Path, environment) -> Builder:
    """A builder for the mod as it was in that commit: its source and compiler options, with the SDK's current headers."""
    folder.mkdir(parents=True)
    if not extract(commit, "Mods/AimAssist", folder):
        raise BuildError(f"no commit {commit} in {REPO}")
    if extract(commit, "Mods/Recorder", folder):  # the mod uses its ray, commits from before that have none
        shutil.copytree(folder / "Mods/Recorder/Src", folder / "Mods/AimAssist/Src/Recorder")
    shutil.copytree(sdk / "ZHMModSDK/Include", folder / "ZHMModSDK/Include")
    mod = folder / "Mods/AimAssist"
    return Builder(sdk, mod / "Src", folder, environment, options=mod / "CMakeLists.txt", include=folder / "ZHMModSDK/Include")


def build_commit(sdk: Path, commit: str, folder: Path, environment) -> Path:
    return commit_builder(sdk, commit, folder, environment).need("bench")


def read_run(output: str) -> tuple[dict[tuple[str, str], float], dict[str, str]]:
    """Median microseconds per (scene, thread), and what each scene drew."""
    times, drawn, scene = {}, {}, ""
    for line in output.splitlines():
        if found := re.match(r"(.+): (\d+ lines, hash \w+)$", line):
            scene, drawn[found[1]] = found[1], found[2]
        elif scene and (found := re.match(r"\s+(game thread|drawing)\s+median\s+([\d.]+)", line)):
            times[scene, found[1]] = float(found[2])
    return times, drawn


def compare(base: Path, new: Path, names: tuple[str, str], logs: Path, rounds: int = ROUNDS) -> tuple[Result, str]:
    """The benchmark's row for the result table, and its own table."""
    start = time.monotonic()
    runs = {"base": [], "again": [], "new": []}
    order = [("base", base), ("new", new), ("again", base)]
    for i in range(rounds):
        for kind, folder in order[i % 3:] + order[:i % 3]:
            code, output = run_process([str(folder / "bench.exe"), "AimAssist.dll", str(NPCS), str(FRAMES)], folder, 60)
            (logs / f"benchmark-{kind}-{i}.log").write_text(output, encoding="utf-8")
            times, drawn = read_run(output)
            if code != 0 or not times:
                why = {None: "hung", 2: "didn't hold the target"}.get(code, f"exit code {code}")
                return Result("benchmark", FAIL, 0, f"{names[kind == 'new']}: {why}", time.monotonic() - start), ""
            runs[kind].append((times, drawn))

    first, last = runs["base"][0], runs["new"][0]
    if first[0].keys() != last[0].keys():
        return Result("benchmark", FAIL, 0, "the two builds didn't run the same scenes", time.monotonic() - start), ""
    middle = lambda kind, key: median(times[key] for times, _ in runs[kind])
    table = [f"\n## Benchmark: {names[0]} against {names[1]}\n",
             f"Microseconds per frame, median of {rounds} rounds with {NPCS} NPCs. Noise: the first build against itself.\n",
             f"| Scene | Thread | {names[0]} | {names[1]} | Noise | |", "|---|---|---|---|---|---|"]
    slower = []
    for key in first[0]:
        before, after = middle("base", key), middle("new", key)
        noise = abs(middle("again", key) - before)
        word = ""
        if abs(after - before) > max(SMALLEST, SLOWER * before, 2 * noise):
            word = "slower" if after > before else "faster"
        if word == "slower":
            slower.append(f"{key[0]}, {key[1]} {before:.1f} -> {after:.1f} us")
        table.append(f"| {key[0]} | {key[1]} | {before:.1f} | {after:.1f} | {noise:.1f} | {word} |")
    changed = [scene for scene in first[1] if first[1][scene] != last[1].get(scene)]
    table.append("\nDrawn lines: " + (f"differ in {', '.join(changed)}" if changed else "the same in both builds"))
    notes = []
    if slower:
        notes.append(f"WARNING slower: {slower[0]}" + (f" and {len(slower) - 1} more" if len(slower) > 1 else ""))
    if changed:
        notes.append(f"draws other lines: {', '.join(changed)}")
    return Result("benchmark", PASS, len(first[0]), "; ".join(notes), time.monotonic() - start), "\n".join(table) + "\n"


def against_commit(new: Builder, name: str, commit: str, old: Future, logs: Path, rounds: int = ROUNDS) -> tuple[Result, str]:
    """old: the commit's bench folder, being built (build_commit)."""
    try:
        folders = new.need("bench"), old.result()
    except Missing as error:
        return Result("benchmark", SKIP, 0, str(error), 0), ""
    except BuildError as error:
        return Result("benchmark", FAIL, 0, f"didn't build: {error}", 0), ""
    return compare(folders[1], folders[0], (commit, name), logs, rounds)


def main() -> int:
    from lab import OUT, SDK, copy_source, fresh
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--sdk", type=Path, default=Path(SDK))
    parser.add_argument("--base", default=BASE)
    parser.add_argument("--rounds", type=int, default=ROUNDS)
    arguments = parser.parse_args()
    top, sdk = fresh(OUT / "benchmark"), arguments.sdk.resolve()
    name = copy_source(sdk, top / "new/src")
    environment = compiler_environment()
    new = Builder(sdk, top / "new/src", top / "new", environment)
    with ThreadPoolExecutor(1) as pool:
        old = pool.submit(build_commit, sdk, arguments.base, top / "base", environment)
        result, table = against_commit(new, name, arguments.base, old, fresh(top / "logs"), arguments.rounds)
    print(table)
    print(f"{result.state}  {result.note} ({result.seconds:.0f} s)")
    return 0 if result.state == PASS else 1


if __name__ == "__main__":
    raise SystemExit(main())
