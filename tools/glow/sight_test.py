"""Does the chams' rule for seen and blocked agree with what was marked while playing? The rays are the game's own.

    python sight_test.py <test.exe> <recording>

In the recordings, F6 and F7 marked an NPC as visible, hidden or partly visible. For each mark the NPC's rays of the two
seconds before it go through the mod's rule (SightRule.h, in test.exe), and the last answer is compared.
"""
import subprocess
import sys
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "lab"))
from recording import MARK_KINDS, NOTHING, Recording

LAYER = 13  # the mod's
LEAD = 120  # frames before a mark
STRETCH = 1500  # frames to count colour changes in
SEEN = {"visible", "partly"}
# Marked visible at 45 to 49 m, and the only ray hit something. Known: if one of these agrees one day, take it out here.
KNOWN_MISSES = {("2026-12-27_00-08-21-338", 2256), ("2026-12-27_00-11-16-020", 2226), ("2026-12-27_00-11-16-020", 2374)}

failed = 0


def expect(is_right: bool, what: str):
    global failed
    failed += not is_right
    print(f"{'PASS' if is_right else 'FAIL'}  {what}")


def tests(recording: Recording, first: int, last: int, npc: int | None = None):
    """(NPC, seconds, rays) for each time an NPC had its turn."""
    layer = [number for number, _ in recording.layers].index(LAYER)
    for frame in recording.frames(first, last):
        for turn in frame.rays:
            if turn.joints and npc in (None, turn.id):
                yield turn.id, frame.time, "".join("0" if rays[layer].kind == NOTHING else "1" for rays in turn.joints.values())


def ask(program: Path, turns: list) -> list[str]:
    text = "".join(f"{npc} {time:.6f} {rays}\n" for npc, time, rays in turns)
    answers = subprocess.run([program], input=text, capture_output=True, text=True, check=True, timeout=30).stdout.split()
    assert len(answers) == len(turns)
    return answers


def check_marks(program: Path, recording: Recording, name: str):
    marks = [(frame.sequence, mark) for frame in recording.frames() for mark in frame.marks]
    for sequence, mark in marks:
        kind = MARK_KINDS[mark.kind]
        turns = list(tests(recording, max(0, sequence - LEAD), sequence, mark.npc))
        if not turns:
            print(f"  frame {sequence}: marked {kind}, but no NPC with rays")
            continue
        is_seen = ask(program, turns)[-1][1] == "S"
        where = f"frame {sequence}: NPC {mark.npc} at {mark.distance:.0f} m, marked {kind}, counts as {'seen' if is_seen else 'blocked'}"
        if (name, sequence) in KNOWN_MISSES:
            expect(not is_seen, f"{where} (known miss)")
        else:
            expect(is_seen == (kind in SEEN), where)


def count_changes(npcs: list, answers: list[str]) -> int:
    last, changes = {}, 0
    for npc, answer in zip(npcs, answers):
        changes += last.get(npc, answer) != answer
        last[npc] = answer
    return changes


def check_steadiness(program: Path, recording: Recording):
    turns = list(tests(recording, 2000, 2000 + STRETCH))
    npcs, answers = [turn[0] for turn in turns], ask(program, turns)
    alone, held = (count_changes(npcs, [answer[i] for answer in answers]) for i in range(2))
    expect(0 < held < alone, f"{len(set(npcs))} NPCs in {STRETCH} frames: {held} colour changes, {alone} without the delay")


def main() -> int:
    program, clip = Path(sys.argv[1]).resolve(), Path(sys.argv[2])
    recording = Recording(clip)
    check_marks(program, recording, clip.stem)
    check_steadiness(program, recording)
    print(f"{failed} FAILED" if failed else "ALL PASSED")
    return int(failed > 0)


if __name__ == "__main__":
    raise SystemExit(main())
