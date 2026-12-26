"""Round trip of a recording: the recorder's real writer (writer_test.cpp) makes files, the reader has to give back the same.

    python -I recording_test.py <test.exe> <recording.py>
"""
import contextlib
import importlib.util
import io
import math
import subprocess
import sys
from pathlib import Path

PROGRAM, READER = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
FOLDER = PROGRAM.parent
spec = importlib.util.spec_from_file_location("recording", READER)
recording = importlib.util.module_from_spec(spec)
sys.modules["recording"] = recording
sys.dont_write_bytecode = True
spec.loader.exec_module(recording)
failed = 0


def expect(good: bool, what: str):
    global failed
    print(f"{'PASS' if good else 'FAIL'}  {what}", flush=True)
    failed += not good


def make(mode: str, *names: str) -> tuple[Path, subprocess.CompletedProcess]:
    paths = [FOLDER / name for name in names]
    for path in paths:
        path.unlink(missing_ok=True)
    return paths[0], subprocess.run([PROGRAM, mode, *paths], capture_output=True, text=True, timeout=40)


def flatten(frame) -> list:
    out = [round(frame.time * 1e6), frame.game_ticks, float(frame.game_delta), float(frame.real_delta), frame.flags, frame.dropped,
           frame.scene, frame.loading_stage, *frame.camera, *frame.player, *frame.render, *frame.projection, frame.render_frame,
           round(frame.render_age * 1e6), *frame.look, *frame.look_reads, frame.active_npcs, frame.npcs_in_range,
           frame.skeletons_tried, frame.ray_micros, frame.capture_micros, frame.crosshair_npc, frame.crosshair_angle]
    for npc in frame.npcs:
        out += [npc.id, int(npc.alive), npc.head_fail, npc.skeleton_fail, npc.ray_state, npc.runtime_id, *npc.position, *npc.axes]
        out += npc.head or ()
        for joint, position in npc.joints.items():
            out += [joint, *position]
    for rays in frame.rays:
        out += [rays.id, rays.pick]
        for joint, results in rays.joints.items():
            out.append(joint)
            for ray in results:
                out += [ray.distance, ray.kind, ray.layer, ray.npc, ray.thing]
    for thing in frame.things:
        out += thing
    for mark in frame.marks:
        out += [mark.kind, mark.state, mark.npc, mark.angle, mark.distance, mark.runner_up, mark.runner_up_angle, mark.press_micros]
    return out


def same(got: list, line: str) -> bool:
    """Whole numbers exactly. Joints are stored in millimetres and axes in 1/16384, so half of that may be lost."""
    wanted = line.split()
    return len(got) == len(wanted) and all(
        isinstance(g, int) and g == int(w[1:]) if w[0] == "i" else math.isclose(g, float(w), rel_tol=1e-6, abs_tol=0.00055)
        for g, w in zip(got, wanted))


def problems_of(path: Path) -> list[str]:
    return recording.Checker(recording.Recording(path)).run().problems()


def test_round_trip():
    path, done = make("good", "good.hmrec", "good.txt")
    expect(done.returncode == 0, "the writer finishes a recording")
    lines = (FOLDER / "good.txt").read_text().splitlines()
    file = recording.Recording(path)
    frames = list(file.frames())
    expect(len(frames) == len(lines) == 300, "all 300 frames are there")
    wrong = [f.sequence for f, line in zip(frames, lines) if not same(flatten(f), line)]
    expect(not wrong, f"every number comes back ({len(lines[0].split())} in the first frame, wrong frames: {wrong[:5]})")
    expect(file.end == (1, 300, 0, 1000 + 299 * 16667) and not file.cut, "the end mark says stopped with the key, 300 frames, none dropped")
    expect(file.header["game_timestamp"] == "6B128685" and file.header["rays"] == "on", "the header has the game build and the settings")
    expect(file.layers == [(13, "ACTOR_VISIBILITY"), (5, "ACTOR_LINE_OF_FIRE"), (3, "HERO_FIRE")], "the header names the ray layers")
    expect(file.masks[13] == 0xda020c4f and len(file.masks) == 26, "the header has the game's layer table")
    expect(len(file.header["joints"].split(",")) == 16 and len(file.header["collidable_layers"].split(",")) == 30, "every joint and layer has a name")


def test_summary():
    checker = recording.Checker(recording.Recording(FOLDER / "good.hmrec")).run()
    text = "\n".join(checker.summary())
    expect(checker.problems() == [], f"nothing wrong is found in a good recording ({checker.problems()[:2]})")
    for part in ("300: 240 playing, 60 paused, 0 loading", "0 dropped; 2 scene(s)", "NPCs 30: 30 seen alive, 4 seen dead", "11 more in range",
                 "head bones: 6720 of 7200 read (not read: Unreadable 480)", "60 deg x240", "correlation -1.00, -0.0430 deg per unit, 2 frames later",
                 "marks: 4, 1 visible, 2 hidden, 1 partly", "STATIC 1160"):
        expect(part in text, f"the summary says '{part}'")


def test_cut_files():
    data = (FOLDER / "good.hmrec").read_bytes()
    file = recording.Recording(FOLDER / "good.hmrec")
    whole = [flatten(f) for f in file.frames()]
    ends = [start + size for _, start, size in file.frame_chunks]
    cut = FOLDER / "cut.hmrec"
    wrong = []
    # Around every tenth chunk border: just before, on it, in the next head, in the next payload.
    for number in range(0, 299, 10):
        for more in (-1, 0, 7, 100):
            cut.write_bytes(data[:ends[number] + more])
            part = recording.Recording(cut)
            count = number + (more >= 0)
            if len(part.frame_chunks) != count or not part.cut or part.end or [flatten(f) for f in part.frames()] != whole[:count]:
                wrong.append((number, more))
    expect(not wrong, f"cut off at 120 places, it reads every frame up to the cut (wrong: {wrong[:3]})")
    found = problems_of(cut)
    expect(len(found) == 1 and "cut off" in found[0], "a cut file is reported as cut, and nothing else")
    for size, what in ((0, "an empty file"), (5, "5 bytes"), (12, "only the first 12 bytes"), (400, "a file cut in its header")):
        cut.write_bytes(data[:size])
        try:
            recording.Recording(cut)
            expect(False, f"{what} is refused")
        except recording.NotARecording:
            expect(True, f"{what} is refused")


def test_damaged_files():
    data = bytearray((FOLDER / "good.hmrec").read_bytes())
    start = recording.Recording(FOLDER / "good.hmrec").frame_chunks[99][1]
    path = FOLDER / "damaged.hmrec"
    data[start + 300] ^= 1
    path.write_bytes(data)
    file = recording.Recording(path)
    expect(len(file.frame_chunks) == 99 and "checksum" in file.cut, "one flipped bit is noticed, the frames before it are kept")
    data[8] = 2
    path.write_bytes(data)
    try:
        recording.Recording(path)
        expect(False, "another format version is refused")
    except recording.NotARecording as error:
        expect("version 2" in str(error), "another format version is refused")


def test_crash():
    path, done = make("crash", "crash.hmrec")
    file = recording.Recording(path)
    expect(done.returncode == 77 and len(file.frame_chunks) == 100 and not file.end, "after a crash all frames up to it can be read")


def test_failed_write():
    file = recording.Recording(FOLDER / "locked.hmrec")
    expect(bool(file.cut) and len(file.frame_chunks) > 0 and len(list(file.frames())) == len(file.frame_chunks),
           f"after a failed write the {len(file.frame_chunks)} frames before it can be read")


def test_drops():
    path, done = make("drops", "drops.hmrec")
    dropped = int(done.stdout.split()[-1])
    file = recording.Recording(path)
    expect(0 < dropped < 300 and file.missing == dropped, f"dropped frames are counted by the writer and seen by the reader ({dropped}, {file.missing})")
    expect(file.end[0] == 2 and file.end[1] == 300 - dropped and file.end[2] == dropped, "the end mark has the same numbers, and why it ended")
    expect(any(p == f"{dropped} frames were dropped" for p in problems_of(path)), "drops are reported as a problem")
    expect([f.dropped for f in file.frames()][-1] > 0, "a later frame carries the count, in case the end is lost")


def test_nonsense():
    path, _ = make("wrong", "wrong.hmrec")
    found = "\n".join(problems_of(path))
    for what in ("camera has a NaN: 1 times, first in frame 21", "an NPC teleported: 3 times, first in frame 31", "in one frame twice",
                 "counts as tested but has no rays", "a ray hit a layer the game's table says it can't", "time doesn't go forward",
                 "a joint over 32 m", "projection makes no sense", "NPC position has a NaN", "no player", "ray goes on behind its joint",
                 "The look input is probably wrong"):
        expect(what in found, f"it finds: {what}")


def test_blind_rays():
    path, _ = make("blind", "blind.hmrec")
    found = "\n".join(problems_of(path))
    expect("rays on ACTOR_VISIBILITY hit anything" in found and "rays on ACTOR_LINE_OF_FIRE hit anything" in found and "HERO_FIRE hit" not in found,
           "a layer on which no ray ever hit is reported")
    expect("no ray ever hit the NPC it was meant for" in found, "and that no ray was ever recognised as hitting an NPC")


def test_command_line():
    done = subprocess.run([sys.executable, "-I", READER, FOLDER / "good.hmrec"], capture_output=True, text=True, timeout=40)
    expect(done.returncode == 0 and done.stdout.rstrip().endswith("no problems found"), "the reader exits with 0 for a good file")
    done = subprocess.run([sys.executable, "-I", READER, FOLDER / "wrong.hmrec"], capture_output=True, text=True, timeout=40)
    expect(done.returncode == 1 and "PROBLEM" in done.stdout, "1 for one with problems")
    done = subprocess.run([sys.executable, "-I", READER, PROGRAM], capture_output=True, text=True, timeout=40)
    expect(done.returncode == 2 and "not a recording" in done.stdout, "2 for something else")
    with contextlib.redirect_stdout(io.StringIO()) as out:
        recording.print_frame(recording.Recording(FOLDER / "good.hmrec"), 31)
    expect("Mark(kind=1" in out.getvalue(), "--frame prints one frame")


for name in ("checks.hmrec", "second.hmrec", "locked.hmrec"):
    (FOLDER / name).unlink(missing_ok=True)
checks = subprocess.run([PROGRAM, "checks", FOLDER], capture_output=True, text=True, timeout=40)
print(checks.stdout, end="")
failed += checks.returncode != 0
for test in (test_round_trip, test_summary, test_cut_files, test_damaged_files, test_crash, test_failed_write, test_drops, test_nonsense, test_blind_rays, test_command_line):
    test()
print(f"{'FAILED' if failed else 'ALL PASSED'} ({failed} failed)")
raise SystemExit(failed != 0)
