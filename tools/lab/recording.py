"""Reads the files Mods/Recorder writes (Retail\\mods\\recordings\\*.hmrec).

    python -I tools/lab/recording.py <file>              check it and print what is in it
    python -I tools/lab/recording.py <file> --frame 120  print one frame

Exit code: 0 fine, 1 something looks wrong (see the PROBLEM lines), 2 not a recording this reader knows.

From another script: recording = Recording(path), then recording.header, recording.end and recording.frames(). replay.py
plays a recording into the mod. The format
is in Mods/Recorder/Src/RecordFormat.h in the SDK repo. Change both together.
"""
import argparse
import math
import struct
import sys
import zlib
from collections import Counter, defaultdict
from dataclasses import dataclass, field
from pathlib import Path

VERSION = 1
PREAMBLE = struct.Struct("<8sI")
CHUNK = struct.Struct("<5I")  # magic, type, size, sequence, crc
CHUNK_MAGIC = 0x4B4E4843
HEADER, FRAME, END = 1, 2, 3
END_REASONS = {1: "stopped with the key", 2: "the mod was unloaded"}

FRAME_HEAD = struct.Struct("<Qq2fIIHB12f12f12f2fII2f2H4H3B2HHf")
NPC_HEAD = struct.Struct("<H4Bi3f9h")
POINT = struct.Struct("<3h")
RAY_NPC_HEAD = struct.Struct("<HBB")
RAY_RESULT = struct.Struct("<fBBHH")
THING = struct.Struct("<HQQ")
MARK = struct.Struct("<BBHffHfQ")
END_CHUNK = struct.Struct("<IIIQ")
SIZES = {"FrameHead": FRAME_HEAD, "NpcHead": NPC_HEAD, "RayNpcHead": RAY_NPC_HEAD, "RayResult": RAY_RESULT,
         "Thing": THING, "Mark": MARK, "EndChunk": END_CHUNK}

PLAYING, PAUSED, CAMERA, PLAYER, RENDER, FOREGROUND, AIM_BUTTON, FIRE_BUTTON, RAYS, BONES, ACTORS = (1 << i for i in range(11))
ALIVE, HAS_HEAD, HAS_SKELETON, JOINT_TOO_FAR = 1, 2, 4, 8
TESTED = 1
RAY_STATES = {1: "tested", 2: "not its turn", 3: "too far", 4: "no bones", 5: "rays off"}
NOTHING, TARGET, OTHER_NPC, PLAYER_HIT, SOMETHING, UNIDENTIFIED = range(6)
HIT_KINDS = ["nothing", "the NPC itself", "another NPC", "47", "something else", "not identified"]
MARK_KINDS = {1: "visible", 2: "hidden", 3: "partly"}
MARK_STATES = {1: "ok", 2: "ambiguous", 3: "no NPC"}
NO_NPC = 0xFFFF
HEAD_JOINT = 3

MAX_SPEED = 30.0  # m/s, over that an NPC teleported
MIN_JUMP = 1.5  # m, a smaller step is never a teleport
MAX_FIGURE = 3.5  # m from the root to a joint of someone alive
LOOK_LAGS = range(4)  # frames between a mouse move and the camera turn
ENOUGH_RAYS = 1000  # on one layer, before it looks odd that none hit
CAMERA_CUT = 10.0  # degrees in one frame, over that it was a cut and not the mouse
ENOUGH_MOVES = 60  # frames with mouse movement, to compare them with the camera
FAR_MARK = 3.0  # degrees off the crosshair, over that it may be the wrong NPC. An estimate, the same as c_FarMark in Recorder.cpp


class NotARecording(Exception):
    pass


@dataclass(slots=True)
class Npc:
    id: int
    alive: bool
    joint_too_far: bool
    head_fail: int
    skeleton_fail: int
    ray_state: int
    runtime_id: int
    position: tuple
    axes: tuple  # X, Y, Z axis in one row of 9
    head: tuple | None
    joints: dict  # joint number -> world position, empty without a skeleton


@dataclass(slots=True)
class Ray:
    distance: float
    kind: int
    layer: int  # ECollidableLayer of what was hit
    npc: int
    thing: int


@dataclass(slots=True)
class RayNpc:
    id: int
    pick: int
    joints: dict  # joint number -> one Ray per layer, in the header's order


@dataclass(slots=True)
class Mark:
    kind: int
    state: int
    npc: int
    angle: float
    distance: float
    runner_up: int
    runner_up_angle: float
    press_micros: int


@dataclass(slots=True)
class Frame:
    sequence: int
    time: float  # seconds since the start
    game_ticks: int
    game_delta: float
    real_delta: float
    flags: int
    dropped: int
    scene: int
    loading_stage: int
    camera: tuple  # right, up, backward, position in one row of 12
    player: tuple
    render: tuple  # right, up, FORWARD, position
    projection: tuple
    render_frame: int
    render_age: float
    look: tuple
    look_reads: tuple
    active_npcs: int
    npcs_in_range: int
    skeletons_tried: int
    ray_micros: int
    capture_micros: int
    crosshair_npc: int
    crosshair_angle: float
    npcs: list = field(default_factory=list)
    rays: list = field(default_factory=list)
    things: list = field(default_factory=list)  # (number, entity id, address)
    marks: list = field(default_factory=list)

    @property
    def fov(self) -> float:
        """Vertical, degrees."""
        return math.degrees(2 * math.atan(1 / self.projection[1])) if self.projection[1] > 0 else 0.0


class Cursor:
    def __init__(self, data: bytes):
        self.data, self.at = data, 0

    def take(self, layout: struct.Struct) -> tuple:
        values = layout.unpack_from(self.data, self.at)
        self.at += layout.size
        return values

    def point(self, root: tuple) -> tuple:
        x, y, z = self.take(POINT)
        return root[0] + x / 1000, root[1] + y / 1000, root[2] + z / 1000


U8, U16 = struct.Struct("<B"), struct.Struct("<H")


def read_npc(cursor: Cursor) -> Npc:
    number, flags, head_fail, skeleton_fail, ray_state, runtime_id, *rest = cursor.take(NPC_HEAD)
    root = tuple(rest[:3])
    head = cursor.point(root) if flags & HAS_HEAD else None
    joints = {}
    if flags & HAS_SKELETON:
        mask = cursor.take(U16)[0]
        joints = {joint: cursor.point(root) for joint in range(16) if mask >> joint & 1}
    return Npc(number, bool(flags & ALIVE), bool(flags & JOINT_TOO_FAR), head_fail, skeleton_fail, ray_state, runtime_id,
               root, tuple(v / 16384 for v in rest[3:]), head, joints)


def read_ray_npc(cursor: Cursor, layers: int) -> RayNpc:
    number, pick, count = cursor.take(RAY_NPC_HEAD)
    joints = {}
    for _ in range(count):
        joint = cursor.take(U8)[0]
        joints[joint] = [Ray(*cursor.take(RAY_RESULT)) for _ in range(layers)]
    return RayNpc(number, pick, joints)


def read_head(sequence: int, cursor: Cursor) -> tuple[Frame, tuple]:
    """The frame without its lists, and how long those are: NPCs, rays, things, marks."""
    v = cursor.take(FRAME_HEAD)
    return Frame(sequence, v[0] / 1e6, *v[1:8], v[8:20], v[20:32], v[32:44], v[44:46], v[46], v[47] / 1e6, v[48:50], v[50:52],
                 v[52], v[53], v[55], *v[59:]), (v[54], *v[56:59])


def read_frame(sequence: int, data: bytes, layers: int) -> Frame:
    cursor = Cursor(data)
    frame, (npc_count, ray_count, thing_count, mark_count) = read_head(sequence, cursor)
    frame.npcs = [read_npc(cursor) for _ in range(npc_count)]
    frame.rays = [read_ray_npc(cursor, layers) for _ in range(ray_count)]
    frame.things = [cursor.take(THING) for _ in range(thing_count)]
    frame.marks = [Mark(*cursor.take(MARK)) for _ in range(mark_count)]
    if cursor.at != len(data):
        raise NotARecording(f"frame {sequence} has {len(data) - cursor.at} bytes too many")
    return frame


class Recording:
    """Finds every whole chunk when it is made, decodes a frame only when frames() gets to it."""

    def __init__(self, path: Path):
        self.data = Path(path).read_bytes()
        self.header: dict[str, str] = {}
        self.end: tuple | None = None  # reason, frames written, frames dropped, time in microseconds
        self.end_sequence = 0
        self.cut = ""  # why reading stopped before an end chunk, "" for a complete file
        self.frame_chunks: list[tuple[int, int, int]] = []  # sequence, offset, size
        self.read_preamble()
        self.read_chunks()
        if not self.header:
            raise NotARecording(f"it ends before its header ({self.cut})")
        self.check_header()

    def read_preamble(self):
        if len(self.data) < PREAMBLE.size:
            raise NotARecording("too short")
        magic, version = PREAMBLE.unpack_from(self.data)
        if magic != b"HMRECORD":
            raise NotARecording("not a recording")
        if version != VERSION:
            raise NotARecording(f"format version {version}, this reader knows {VERSION}")

    def read_chunks(self):
        at = PREAMBLE.size
        while not self.end:
            if at == len(self.data):
                self.cut = "no end mark, cut off after a whole frame"
                return
            if at + CHUNK.size > len(self.data):
                self.cut = f"{len(self.data) - at} bytes of a cut-off chunk at the end"
                return
            magic, kind, size, sequence, crc = CHUNK.unpack_from(self.data, at)
            start = at + CHUNK.size
            if magic != CHUNK_MAGIC:
                self.cut = f"garbage at byte {at}, the {len(self.data) - at} bytes from there on are ignored"
                return
            if start + size > len(self.data):
                self.cut = f"{len(self.data) - at} bytes of a cut-off chunk at the end"
                return
            if zlib.crc32(self.data[start:start + size], zlib.crc32(self.data[at + 4:at + 16])) != crc:
                self.cut = f"checksum wrong at byte {at}, the {len(self.data) - at} bytes from there on are ignored"
                return
            self.read_chunk(kind, sequence, start, size)
            at = start + size

    def read_chunk(self, kind: int, sequence: int, start: int, size: int):
        if kind == HEADER:
            text = self.data[start:start + size].decode("utf-8", "replace")
            self.header = dict(line.split("=", 1) for line in text.splitlines() if "=" in line)
        elif kind == FRAME:
            self.frame_chunks.append((sequence, start, size))
        elif kind == END:
            self.end, self.end_sequence = END_CHUNK.unpack_from(self.data, start), sequence

    def check_header(self):
        sizes = dict(pair.split(":") for pair in self.header.get("sizes", "").split(",") if ":" in pair)
        wrong = [name for name, layout in SIZES.items() if sizes.get(name) != str(layout.size)]
        if wrong:
            raise NotARecording(f"written with another layout: {', '.join(wrong)}")

    @property
    def layers(self) -> list[tuple[int, str]]:
        """The ray layers, in the order of every joint's results."""
        pairs = (entry.split(":") for entry in self.header["ray_layers"].split(","))
        return [(int(number), name) for number, name in pairs]

    @property
    def masks(self) -> list[int]:
        """Per ray layer, the collidable layers it can hit, as the game had them."""
        return [int(value, 16) for value in self.header.get("layer_masks", "").split(",") if value]

    @property
    def missing(self) -> int:
        """Dropped frames. Every frame has a number, so each one shows as a gap."""
        last = self.end_sequence - 1 if self.end else self.frame_chunks[-1][0] if self.frame_chunks else 0
        return last - len(self.frame_chunks)

    def frames(self, first: int = 0, last: float = math.inf):
        """The frames numbered first to last, both included. The others aren't decoded."""
        layers = len(self.layers)
        for sequence, start, size in self.frame_chunks:
            if first <= sequence <= last:
                yield read_frame(sequence, self.data[start:start + size], layers)

    def heads(self):
        """Every frame without its NPCs, rays, things and marks. Quick."""
        for sequence, start, size in self.frame_chunks:
            yield read_head(sequence, Cursor(self.data[start:start + FRAME_HEAD.size]))[0]


def finite(values) -> bool:
    return all(map(math.isfinite, values))


def unit_axes(values: tuple) -> bool:
    return all(abs(math.hypot(*values[i:i + 3]) - 1) < 0.02 for i in (0, 3, 6))


def camera_yaw(frame: Frame) -> float:
    return math.degrees(math.atan2(-frame.camera[7], -frame.camera[6]))


def correlation(xs: list[float], ys: list[float]) -> tuple[float, float]:
    """Pearson's r, and the slope of y over x."""
    n = len(xs)
    if n < 2:
        return 0.0, 0.0
    mean_x, mean_y = sum(xs) / n, sum(ys) / n
    xx = sum((x - mean_x) ** 2 for x in xs)
    yy = sum((y - mean_y) ** 2 for y in ys)
    xy = sum((x - mean_x) * (y - mean_y) for x, y in zip(xs, ys))
    return (xy / math.sqrt(xx * yy), xy / xx) if xx > 0 and yy > 0 else (0.0, 0.0)


class LookCheck:
    """Does the recorded mouse input turn the recorded camera? Uses the most common zoom, the turn depends on it."""

    def __init__(self):
        self.runs = defaultdict(list)  # zoom -> runs of (look, turn) in frames that follow each other
        self.last = None

    def add(self, frame: Frame):
        usable = frame.flags & PLAYING and frame.flags & CAMERA and finite(frame.camera) and finite(frame.look)
        if not usable:
            self.last = None
            return
        yaw, zoom = camera_yaw(frame), round(frame.projection[1], 1)
        turn = (yaw - self.last[1] + 180) % 360 - 180 if self.last else 0.0
        follows = self.last and self.last[0] == frame.sequence - 1 and self.last[2] == zoom
        if follows and abs(turn) < CAMERA_CUT:
            self.runs[zoom][-1].append((frame.look[0], turn))
        else:
            self.runs[zoom].append([])
        self.last = frame.sequence, yaw, zoom

    def result(self) -> tuple[str, str]:
        """What was found, and what is wrong with it if anything is."""
        runs = max(self.runs.values(), key=lambda runs: sum(map(len, runs)), default=[])
        moves = sum(look != 0 for run in runs for look, _ in run)
        if moves < ENOUGH_MOVES:
            return f"mouse and camera: only {moves} frames with mouse movement, too few to compare", "The mouse is not checked, record more turning"
        best = (0.0, 0.0, 0)
        for lag in LOOK_LAGS:
            pairs = [(run[i][0], run[i + lag][1]) for run in runs for i in range(len(run) - lag)]
            r, gain = correlation([p[0] for p in pairs], [p[1] for p in pairs])
            if abs(r) > abs(best[0]):
                best = r, gain, lag
        r, gain, lag = best
        return f"mouse and camera: correlation {r:+.2f}, {gain:+.4f} deg per unit, {lag} frames later", "" if abs(r) >= 0.5 else "The look input is probably wrong"


class AxisReads:
    """How often the game read one mouse axis in each playing frame, and whether anything ever came of it."""

    def __init__(self, name: str):
        self.name = name
        self.frames = self.read = 0
        self.unread, self.repeated = [], []  # frame numbers
        self.has_moved = False

    def add(self, sequence: int, value: float, reads: int):
        self.frames += 1
        self.read += reads > 0
        self.has_moved |= value != 0
        if reads == 0:
            self.unread.append(sequence)
        elif reads > 1:
            self.repeated.append(sequence)

    def problems(self) -> list[str]:
        found = []
        if self.unread:
            found.append(f"the game didn't read the mouse {self.name} in {len(self.unread)} of {self.frames} playing frames, first in frame {self.unread[0]}")
        if self.repeated:
            found.append(f"the game read the mouse {self.name} more than once in {len(self.repeated)} of {self.frames} playing frames, first in frame {self.repeated[0]}")
        if self.read and not self.has_moved:
            found.append(f"the mouse {self.name} was read in {self.read} frames and was 0 every time")
        return found


class Checker:
    """Goes over every frame once and collects the summary and everything that looks wrong."""

    def __init__(self, recording: Recording):
        self.recording = recording
        self.masks = recording.masks
        self.wrong = Counter()  # what -> how often
        self.first_wrong: dict[str, int] = {}
        self.look = LookCheck()
        self.axes = AxisReads("left-right"), AxisReads("up-down")
        self.frames = self.playing = self.paused = self.other = 0
        self.times: list[float] = []
        self.npcs: dict[int, list[bool]] = {}  # id -> [seen alive, seen dead]
        self.head_fails, self.skeleton_fails = Counter(), Counter()
        self.ray_states, self.hits = Counter(), Counter()
        self.hit_layers: dict[int, Counter] = defaultdict(Counter)
        self.fovs = Counter()
        self.scenes, self.max_npcs, self.not_recorded = set(), 0, 0
        self.ray_micros, self.capture_micros = [], []
        self.marks: list[tuple[Frame, Mark]] = []
        self.things: dict[int, int] = {}
        self.last_seen: dict[int, tuple[float, tuple]] = {}
        self.last_time = -1.0

    def note(self, what: str, frame: Frame, count: int = 1):
        self.wrong[what] += count
        self.first_wrong.setdefault(what, frame.sequence)

    def run(self):
        for frame in self.recording.frames():
            self.add(frame)
        return self

    def add(self, frame: Frame):
        self.frames += 1
        self.times.append(frame.time)
        if frame.time <= self.last_time:
            self.note("time doesn't go forward", frame)
        self.last_time = frame.time
        self.scenes.add(frame.scene)
        self.look.add(frame)
        for number, entity_id, _ in frame.things:
            self.things[number] = entity_id
        self.marks += [(frame, mark) for mark in frame.marks]
        if not frame.flags & PLAYING:
            self.paused += bool(frame.flags & PAUSED) or frame.loading_stage == 8
            self.other += not frame.flags & PAUSED and frame.loading_stage != 8
            self.last_seen.clear()
            return
        self.playing += 1
        self.check_mouse(frame)
        self.check_views(frame)
        self.check_npcs(frame)
        self.check_rays(frame)
        self.ray_micros.append(frame.ray_micros)
        self.capture_micros.append(frame.capture_micros)

    def check_mouse(self, frame: Frame):
        for axis, value, reads in zip(self.axes, frame.look, frame.look_reads):
            axis.add(frame.sequence, value, reads)
        if not finite(frame.look):
            self.note("mouse input has a NaN", frame)

    def check_views(self, frame: Frame):
        if not frame.flags & CAMERA:
            self.note("no camera", frame)
        elif not finite(frame.camera):
            self.note("camera has a NaN", frame)
        elif not unit_axes(frame.camera):
            self.note("camera axes aren't unit length", frame)
        if not frame.flags & PLAYER:
            self.note("no player", frame)
        elif not finite(frame.player):
            self.note("player has a NaN", frame)
        if not frame.flags & RENDER:
            self.note("no projection", frame)
        elif not finite(frame.render + frame.projection) or not 0.2 < frame.projection[1] < 200:
            self.note("projection makes no sense", frame)
        else:
            self.fovs[round(frame.fov)] += 1
            if frame.flags & CAMERA and math.dist(frame.camera[9:], frame.render[9:]) > 5:
                self.note("drawn camera is over 5 m from the game's", frame)
        if frame.flags & CAMERA and not frame.flags & ACTORS:  # without a camera it isn't asked for
            self.note("no NPC list", frame)

    def check_npcs(self, frame: Frame):
        self.max_npcs = max(self.max_npcs, len(frame.npcs))
        self.not_recorded = max(self.not_recorded, frame.npcs_in_range - len(frame.npcs))
        if len({npc.id for npc in frame.npcs}) != len(frame.npcs):
            self.note("an NPC is in one frame twice, or has no number", frame)
        seen = {}
        for npc in frame.npcs:
            life = self.npcs.setdefault(npc.id, [False, False])
            life[not npc.alive] = True
            self.head_fails[npc.head_fail] += 1
            self.skeleton_fails[npc.skeleton_fail] += 1
            self.ray_states[npc.ray_state] += 1
            if not finite(npc.position):
                self.note("NPC position has a NaN", frame)
                continue
            self.check_npc(frame, npc)
            seen[npc.id] = frame.time, npc.position
        self.last_seen = seen

    def check_npc(self, frame: Frame, npc: Npc):
        if not unit_axes(npc.axes):
            self.note("NPC axes aren't unit length", frame)
        if npc.joint_too_far:
            self.note("a joint over 32 m from its NPC was left out", frame)
        if npc.alive and any(math.dist(npc.position, joint) > MAX_FIGURE for joint in npc.joints.values()):
            self.note("a joint is too far from its NPC", frame)
        if npc.id in self.last_seen:
            time, position = self.last_seen[npc.id]
            step = math.dist(position, npc.position)
            if step > MIN_JUMP and step > MAX_SPEED * (frame.time - time):
                self.note("an NPC teleported", frame)

    def check_rays(self, frame: Frame):
        npcs = {npc.id: npc for npc in frame.npcs}
        tested = {npc.id for npc in frame.npcs if npc.ray_state == TESTED}
        if tested != {rays.id for rays in frame.rays} or any(not rays.joints for rays in frame.rays):
            self.note("an NPC counts as tested but has no rays, or the other way round", frame)
        for rays in frame.rays:
            npc = npcs.get(rays.id)
            for joint, results in rays.joints.items():
                target = npc.joints.get(joint) if npc else None
                for layer, ray in enumerate(results):
                    self.check_ray(frame, layer, ray, target)

    def check_ray(self, frame: Frame, layer: int, ray: Ray, target: tuple | None):
        self.hits[layer, ray.kind] += 1
        if ray.kind > UNIDENTIFIED:
            self.note("unknown kind of hit", frame)
        if not math.isfinite(ray.distance) or ray.distance < 0:
            self.note("ray distance makes no sense", frame)
        elif target and frame.flags & CAMERA and ray.distance > math.dist(frame.camera[9:], target) + 0.05:
            self.note("ray goes on behind its joint", frame)
        if ray.kind == NOTHING:
            return
        self.hit_layers[layer][ray.layer] += 1
        number = self.recording.layers[layer][0]
        if number < len(self.masks) and not self.masks[number] >> (ray.layer & 31) & 1:
            self.note("a ray hit a layer the game's table says it can't", frame)

    # ---- What to say ----

    def names(self, key: str) -> list[str]:
        return self.recording.header.get(key, "").split(",")

    def problems(self) -> list[str]:
        recording, found = self.recording, []
        if recording.cut:
            found.append(f"the file is cut off: {recording.cut}. {self.frames} frames before that are fine")
        if recording.missing:
            found.append(f"{recording.missing} frames were dropped")
        if recording.end and recording.end[1] != self.frames:
            found.append(f"the end mark says {recording.end[1]} frames, the file has {self.frames}")
        if recording.header.get("rays") != "on":
            found.append(f"no rays: {recording.header.get('rays')}")
        if not self.playing:
            found.append("no frame from inside a level")
        if self.playing and not self.npcs:
            found.append("not one NPC")
        if self.npcs and self.head_fails[0] < 0.5 * sum(self.head_fails.values()):
            found.append("over half of the head reads failed")
        if self.npcs and recording.header.get("rays") == "on" and not self.hits:
            found.append("not one ray")
        found += self.ray_problems()
        found += [f"{what}: {count} times, first in frame {self.first_wrong[what]}" for what, count in self.wrong.most_common()]
        found += [problem for axis in self.axes for problem in axis.problems()]
        look, problem = self.look.result()
        if problem:
            found.append(f"{look}. {problem}")
        return found + self.mark_problems()

    def ray_problems(self) -> list[str]:
        layers, rays, found = range(len(self.recording.layers)), 0, []
        for layer in layers:
            rays = sum(self.hits[layer, kind] for kind in range(6))
            if rays >= ENOUGH_RAYS and self.hits[layer, NOTHING] == rays:
                found.append(f"none of the {rays} rays on {self.recording.layers[layer][1]} hit anything")
        if rays >= ENOUGH_RAYS and not any(self.hits[layer, TARGET] for layer in layers):
            found.append("no ray ever hit the NPC it was meant for, so hits on NPCs are probably not recognised")
        return found

    def mark_problems(self) -> list[str]:
        return [f"the {MARK_KINDS.get(mark.kind, mark.kind)} mark at {mark.press_micros / 1e6:.1f} s on NPC {mark.npc} is {mark.angle:.1f} degrees off the crosshair. "
                f"It may be the wrong person, don't use it (the limit of {FAR_MARK:.0f} is an estimate)"
                for _, mark in self.marks if mark.npc != NO_NPC and not mark.angle <= FAR_MARK]

    def fail_text(self, fails: Counter) -> str:
        names = self.names("bone_fails")
        total = sum(fails.values())
        bad = [f"{names[k] if k < len(names) else k} {n}" for k, n in fails.most_common() if k]
        return f"{fails[0]} of {total} read" + (f" (not read: {', '.join(bad)})" if bad else "")

    def summary(self) -> list[str]:
        header, times = self.recording.header, self.times
        length = times[-1] - times[0] if times else 0.0
        steps = sorted(b - a for a, b in zip(times, times[1:]))
        alive = sum(life[0] for life in self.npcs.values())
        dead = sum(life[1] for life in self.npcs.values())
        end = self.recording.end
        lines = [
            f"game build {header.get('game_timestamp')}, recorder {header.get('recorder')}, started {header.get('started')}",
            f"length {length:.1f} s, {len(self.recording.data) / 1e6:.1f} MB, " + (END_REASONS.get(end[0], "?") if end else "cut off"),
            f"frames {self.frames}: {self.playing} playing, {self.paused} paused, {self.other} loading or in menus; "
            f"{self.recording.missing} dropped; {len(self.scenes)} scene(s)",
        ]
        if steps and length > 0:
            lines.append(f"frame rate {len(steps) / length:.0f} on average, longest gap {steps[-1] * 1000:.0f} ms")
        lines += [
            f"NPCs {len(self.npcs)}: {alive} seen alive, {dead} seen dead, up to {self.max_npcs} in a frame"
            + (f", up to {self.not_recorded} more in range not recorded" if self.not_recorded > 0 else ""),
            f"head bones: {self.fail_text(self.head_fails)}",
            f"skeletons: {self.fail_text(self.skeleton_fails)}",
            "vertical FOV: " + (", ".join(f"{fov} deg x{n}" for fov, n in self.fovs.most_common(6)) or "none"),
            self.look.result()[0],
        ]
        return lines + self.ray_lines() + self.mark_lines()

    def ray_lines(self) -> list[str]:
        lines = ["NPC frames: " + (", ".join(f"{RAY_STATES.get(k, k)} {n}" for k, n in self.ray_states.most_common()) or "none")]
        names = self.names("collidable_layers")
        for layer, (number, name) in enumerate(self.recording.layers):
            counts = [f"{HIT_KINDS[kind]} {self.hits[layer, kind]}" for kind in range(6) if self.hits[layer, kind]]
            lines.append(f"rays on {number} {name}: {', '.join(counts) or 'none'}")
            hit = [f"{names[k] if k < len(names) else k} {n}" for k, n in self.hit_layers[layer].most_common(6)]
            if hit:
                lines.append(f"    hit layers: {', '.join(hit)}")
        if self.ray_micros:
            lines.append(f"time per frame: rays {sum(self.ray_micros) / len(self.ray_micros):.0f} us (most {max(self.ray_micros)}), "
                         f"everything {sum(self.capture_micros) / len(self.capture_micros):.0f} us (most {max(self.capture_micros)})")
        return lines

    def mark_lines(self) -> list[str]:
        """Each mark, and how the rays of its frame compare: the answer to which layer means 'seen'."""
        lines = [f"marks: {len(self.marks)}" + "".join(
            f", {n} {MARK_KINDS.get(kind, kind)}" for kind, n in sorted(Counter(mark.kind for _, mark in self.marks).items()))]
        head_joints = self.names("joints")
        for frame, mark in self.marks:
            rays = next((r for r in frame.rays if r.id == mark.npc), None)
            text = f"  {mark.press_micros / 1e6:7.1f} s  {MARK_KINDS.get(mark.kind, mark.kind):<8} {MARK_STATES.get(mark.state, mark.state)}"
            if mark.npc != NO_NPC:
                text += f", NPC {mark.npc}, {mark.distance:.1f} m, {mark.angle:.1f} deg off"
            if rays:
                text += "; joints reached: " + ", ".join(f"{name} {self.reached(rays, layer)}/{len(rays.joints)}"
                                                        for layer, (_, name) in enumerate(self.recording.layers))
            elif mark.npc != NO_NPC:
                text += "; no rays"
            lines.append(text)
        return lines

    @staticmethod
    def reached(rays: RayNpc, layer: int) -> int:
        """Joints the ray got to: nothing in the way, or the NPC's own body."""
        return sum(results[layer].kind in (NOTHING, TARGET) for results in rays.joints.values())


def print_frame(recording: Recording, number: int) -> int:
    frame = next((f for f in recording.frames() if f.sequence == number), None)
    if not frame:
        print(f"no frame {number}")
        return 1
    for name in Frame.__slots__:
        value = getattr(frame, name)
        if isinstance(value, list):
            print(f"{name}:")
            print("".join(f"  {entry}\n" for entry in value), end="")
        else:
            print(f"{name}: {value}")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("file", type=Path)
    parser.add_argument("--frame", type=int)
    arguments = parser.parse_args()
    try:
        recording = Recording(arguments.file)
        if arguments.frame is not None:
            return print_frame(recording, arguments.frame)
        checker = Checker(recording).run()
    except (NotARecording, OSError) as error:
        print(f"can't read {arguments.file.name}: {error}")
        return 2
    print("\n".join(checker.summary()))
    problems = checker.problems()
    print("\n".join(f"PROBLEM  {problem}" for problem in problems) or "no problems found")
    return 1 if problems else 0


if __name__ == "__main__":
    raise SystemExit(main())
