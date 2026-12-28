"""Shows that scores.py notices a worse aim: makes the aim slow, too strong or low in copies of the mod, and scores them on the recordings.

    python -I tools/lab/planted_scores.py

Exit code 0: each copy is worse, in the measure that belongs to it. The worktree is only read. About a minute and a half.
"""
import ctypes
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import score_compare as compare
from build import REPO, Builder, compiler_environment
from lab import CLIPS, OUT, SDK, copy_recorder, copy_source, fresh
from planted import Bug, plant
from scores import LAG, WORKERS, Build, grade_all, list_jobs, notes, table_text, tables
from score_compare import WORSE

TURN = "    const float s_Turn = std::hypot(s_TurnYaw, s_TurnPitch);\n"
HEAD = "    const SVector3 s_Up(0.f, 0.f, s_Settings.m_BoneOffsetUp);\n"
BUGS = {  # and the measure that has to notice it
    "stays_on": Bug("slow", "every turn is a third of what it should be", "AimAssist.cpp", TURN, "    s_TurnYaw *= 0.33f, s_TurnPitch *= 0.33f;\n" + TURN),
    "overshoot": Bug("overshoots", "turns twice as strong, and the turn still on its way is forgotten", "AimAssist.cpp", TURN,
                     "    if (!m_Aimbot.m_InDeadZone) {\n        s_TurnYaw = 2.f * s_Settings.m_Strength * s_ErrorYaw;\n"
                     "        s_TurnPitch = 2.f * s_Settings.m_Strength * s_ErrorPitch;\n    }\n" + TURN),
    "settled_miss": Bug("low", "the aim is 20 cm low", "AimAssist.cpp", HEAD, HEAD.replace("m_BoneOffsetUp", "m_BoneOffsetUp - 0.2f")),
}


def main() -> int:
    start, sdk = time.monotonic(), Path(SDK)
    ctypes.windll.kernel32.SetErrorMode(3)
    clips = sorted(Path(CLIPS).glob("*.hmrec"))
    if not clips:
        print(f"No recordings in {CLIPS}")
        return 2
    top = fresh(OUT / "planted-scores")
    clean = top / "none/src"
    copy_source(sdk, clean)
    copy_recorder(REPO, clean / "Recorder")
    environment = compiler_environment()
    base = Builder(sdk, clean, top / "none", environment)
    base.need("replay")
    copies = [Builder(sdk, plant(bug, clean, top / bug.name), top / bug.name, environment, base=base, changed=bug.file) for bug in BUGS.values()]
    with ThreadPoolExecutor(len(copies)) as pool:
        folders = [base.need("replay"), *pool.map(lambda builder: builder.need("replay"), copies)]
    names = ["good", *(bug.name for bug in BUGS.values())]
    builds = [Build(name, folder / "bench.exe") for name, folder in zip(names, folders)]
    graded = grade_all(list_jobs(clips, builds, (LAG,))[0], WORKERS)

    failed = False
    for measure, bug in BUGS.items():
        found = tables(graded, "good", bug.name, LAG)
        moved = {row.measure.field: row.verdict for row in found[0].rows}
        is_right = compare.verdict(found) == WORSE and moved[measure] == WORSE
        failed |= not is_right
        print(f"\n{'right' if is_right else 'WRONG'}  {bug.what}: {compare.verdict(found)}\n")
        print("\n".join(line for table in found for line in table_text(table, ("good", bug.name))))
        print("\n".join(notes(found)))
    print(f"\n{'FAILED' if failed else 'ALL NOTICED'}, {time.monotonic() - start:.0f} s")
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
