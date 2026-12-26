"""Runs the real Recorder.dll in the stand-in game (scene.cpp), then checks what its recordings say about that game.

    python -I scene_test.py <bench.exe> <recording.py>
"""
import importlib.util
import math
import shutil
import subprocess
import sys
from pathlib import Path

PROGRAM, READER = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
FOLDER = PROGRAM.parent
sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location("recording", READER)
recording = importlib.util.module_from_spec(spec)
sys.modules["recording"] = recording
spec.loader.exec_module(recording)
failed = 0
WALL, GLASS = 0x1111222233334444, 0x5555666677778888
SEEN, FIRE, SHOT = 0, 1, 2  # places of the layers 13, 5 and 3 in a joint's results


def expect(good: bool, what: str):
    global failed
    print(f"{'PASS' if good else 'FAIL'}  {what}", flush=True)
    failed += not good


shutil.rmtree(FOLDER / "mods", ignore_errors=True)
done = subprocess.run([PROGRAM], cwd=FOLDER, capture_output=True, text=True, timeout=60)
print(done.stdout, end="")
expect(done.returncode == 0 and "SCENE DONE" in done.stdout, "the game ran to its end")
heads = {int(w[1]): tuple(map(float, w[2:])) for w in (line.split() for line in done.stdout.splitlines()) if w and w[0] == "HEAD"}
files = sorted((FOLDER / "mods/recordings").glob("*.hmrec"))
expect(len(files) == 3, "three recordings, in mods/recordings beside the exe")
if len(files) != 3:
    print(f"FAILED ({failed} failed)")
    raise SystemExit(1)

first = recording.Recording(files[0])
frames = list(first.frames())
playing = [f for f in frames if f.flags & recording.PLAYING]
level = [f for f in playing if f.scene == 0]
by_id = {npc.runtime_id: npc for npc in level[-1].npcs}
number = {runtime_id: npc.id for runtime_id, npc in by_id.items()}


def rays_of(runtime_id: int, layer: int, frames=level) -> list:
    return [results[layer] for f in frames for rays in f.rays if rays.id == number[runtime_id] for results in rays.joints.values()]


def kinds(rays: list) -> set:
    return {ray.kind for ray in rays}


expect(first.end and first.end[0] == 1 and first.missing == 0, "the first ends with the key, no frame is missing")
expect(first.header["rays"] == "on" and first.masks[13] == 0xda020c4f and first.masks[3] == 0xce632fff, "the layer table comes from the game")
expect(first.header["game_timestamp"] == "6B128685" and first.header["aimassist_loaded"] == "no", "the header has the build, and that AimAssist isn't there")
expect(len(first.header["bone_fails"].split(",")) == 24, "every reason for a failed bone read has a name")
expect(set(by_id) == {*range(1000, 1011)} - {1006}, "everyone within 80 m is there, nobody further away")
expect(all(npc.id == number[npc.runtime_id] for f in level for npc in f.npcs), "each NPC keeps its number")
readable = [npc for npc in by_id.values() if npc.runtime_id != 1004]
expect(all(npc.head and math.dist(npc.head, heads[npc.runtime_id]) < 0.002 for npc in readable), "heads are where they are, to 2 mm")
expect(all(math.dist(npc.joints[3], npc.head) < 0.002 and len(npc.joints) == 16 for npc in readable), "and so are the skeletons' heads")
expect([npc.alive for npc in by_id.values()].count(False) == 1 and not by_id[1003].alive, "one is dead")
busy = first.header["bone_fails"].split(",")[by_id[1004].head_fail]
expect(by_id[1004].head is None and not by_id[1004].joints and "writ" in busy.lower() + "writ" * ("busy" in busy.lower()), f"the unreadable one has the reason ({busy})")
expect(recording.RAY_STATES[by_id[1004].ray_state] == "no bones" and recording.RAY_STATES[by_id[1005].ray_state] == "too far", "no bones and too far aren't tested, and say so")
expect(all(npc.ray_state in (1, 2) for f in level for npc in f.npcs if npc.runtime_id not in (1004, 1005)), "the others are tested or wait for their turn")
expect(all(rays_of(i, SEEN) for i in range(1000, 1011) if i in number and i not in (1004, 1005)), "everyone gets a turn")
expect(all(len(f.rays) == 4 and all(len(r.joints) == 7 for r in f.rays) for f in level), "4 NPCs a frame, 7 joints each")

things = {n: entity for f in frames for n, entity, _ in f.things}
expect(kinds(rays_of(1000, SEEN)) == {recording.NOTHING} and kinds(rays_of(1000, SHOT)) == {recording.TARGET}, "in the open: nothing in the way, a shot hits the NPC itself")
wall = rays_of(1001, SEEN)
expect(kinds(wall) == {recording.SOMETHING} and {things[r.thing] for r in wall} == {WALL} and {r.layer for r in wall} == {1}, "behind the wall: it is hit on layer 13, by its entity id")
far = math.dist(level[0].camera[9:], heads[1001])
expect(all(0.55 * far < r.distance < 0.75 * far for r in wall), f"at the wall's distance ({wall[0].distance:.2f} of {far:.2f} m)")
expect(kinds(rays_of(1002, SEEN)) == kinds(rays_of(1002, FIRE)) == {recording.NOTHING}, "behind glass: layers 13 and 5 go through")
glass = rays_of(1002, SHOT)
expect({things.get(r.thing) for r in glass} == {GLASS} and {r.layer for r in glass} == {7}, "layer 3 stops at the glass")

marks = [(f, m) for f in frames for m in f.marks]
expect([(m.kind, m.state) for _, m in marks] == [(1, 1), (2, 1), (3, 1), (1, 1), (1, 3)], "five marks: visible, hidden, partly, far off, nobody. The one in the pause isn't there")
expect([m.npc for _, m in marks[:4]] == [number[1000], number[1001], number[1002], number[1000]] and marks[4][1].npc == recording.NO_NPC, "each on the right NPC")
expect(all(m.angle < 3 for _, m in marks[:3]) and 5.9 < marks[3][1].angle < 7, f"with its angle off the crosshair ({marks[3][1].angle:.1f} for the far one)")
expect(all(any(r.id == m.npc and len(r.joints) == 7 for r in f.rays) for f, m in marks[:4]), "and its rays are in the same frame")
expect(all(0 <= f.time - m.press_micros / 1e6 < 0.05 for f, m in marks), "within 50 ms of the key")

paused = [f for f in frames if f.flags & recording.PAUSED]
expect(len(paused) == 45 and not any(f.flags & recording.PLAYING or f.npcs for f in paused), "the pause is there, without NPCs")
loading = [f for f in frames if f.loading_stage != 8]
expect(len(loading) == 28 and {f.loading_stage for f in loading} == set(range(1, 8)) and not any(f.npcs for f in loading), "so is the loading, stage by stage")
second_level = [f for f in playing if f.scene == 1]
new = {npc.id for f in second_level for npc in f.npcs}
expect(new and not new & {npc.id for f in level for npc in f.npcs}, "the same addresses in a new level are new NPCs")
missing = recording.Checker(first).run()
expected = {"no camera": 5, "no player": 6, "no NPC list": 7}
expect(dict(missing.wrong) == expected, f"what was missing is noticed, and nothing else ({dict(missing.wrong)})")
expect(any(r.kind == recording.UNIDENTIFIED for f in second_level for rays in f.rays for x in rays.joints.values() for r in x), "a hit that names nonsense is 'not identified'")
far = [p for p in missing.problems() if "off the crosshair" in p]
expect(len(far) == 1 and f"NPC {number[1000]}" in far[0], f"the reader reports the far mark, not the one on nobody ({far})")
off = [f for f in second_level if f.npcs and not f.flags & recording.RAYS]
expect(len(off) == 9 and all(npc.ray_state == 5 for f in off for npc in f.npcs) and not any(f.rays for f in off), "without a collision manager nobody counts as tested")
expect("2 frames later" in missing.look.result()[0] and not missing.look.result()[1], f"the mouse turns the camera: {missing.look.result()[0]}")
expect(all(abs(f.fov - 60) < 0.01 for f in level[5:]) and all(math.dist(f.camera[9:], f.render[9:]) < 0.01 for f in level[5:]), "the drawn camera and its FOV are there")
expect(all(f.look_reads == (1, 1) for f in frames[1:]), "one mouse read a frame, as the game made it")

second = recording.Recording(files[1])
expect(second.header["rays"] == "unknown ray function" and all(npc.ray_state == 5 for f in second.frames() for npc in f.npcs),
       "the header says why there are no rays, and nobody counts as tested")
expect("no rays: unknown ray function" in recording.Checker(second).run().problems(), "the reader reports it")

third = recording.Recording(files[2])
expect(third.end and third.end[0] == 2 and len(third.frame_chunks) >= 60, "unloading the mod finishes the recording")
expect(third.missing == third.end[2] > 0, f"frames were dropped while the disk hung, and counted ({third.missing})")
marks = [(f, m) for f in third.frames() for m in f.marks]
expect(len(marks) == 1 and marks[0][0].time - marks[0][1].press_micros / 1e6 > 0.2, "the mark pressed then is there once, in a later frame")
expect(any(r.id == marks[0][1].npc and r.pick == 1 for r in marks[0][0].rays), "with rays at the NPC of the press")
print(f"{'FAILED' if failed else 'ALL PASSED'} ({failed} failed)")
raise SystemExit(failed != 0)
