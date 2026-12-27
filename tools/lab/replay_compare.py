"""Compares what the mod read and did in a replay (the dump of replay.cpp) with the recording, as recording.py reads it."""
import math
import struct
from collections import Counter, deque
from dataclasses import dataclass, field

import recording
from recording import CAMERA, PLAYER, PLAYING, TESTED, Frame, Npc

STEP = struct.Struct("<I4B4H3IQ3f3f3f2f3f3f")
NPC = struct.Struct("<HBB3fB")
RAY_JOINT = struct.Struct("<B" + 3 * "fBBHH")
SEEN = struct.Struct("<H3f")
FIGURE = struct.Struct("<HBBBBI48f")

UPDATE_RAN, CAMERA_MODELLED, CAUGHT_UP, VIEW_HELD = 1, 2, 4, 8
SKELETON, HEAD_ONLY, SAME_FAILURE, OTHER_FAILURE = 1, 2, 3, 4  # how an NPC's bones were given to the mod
CHEST, HEAD = 1, recording.HEAD_JOINT
NOBODY = recording.NO_NPC

# How far what the mod read may be from the recording. The recording itself is rounded to whole millimetres.
MAX_OFF = 0.0001  # metres
MAX_ANGLE_OFF = 0.001  # degrees
MAX_DRIFT = 0.051  # degrees, camera=mouse: replay.cpp goes back to the recorded camera at 0.05
RANGE_EDGE = 0.01  # metres: an NPC this close to the edge of the mod's range may be in or out
POSE_LIFE = 3  # frames the mod keeps drawing a pose it couldn't read again
DRAWING_ENDS = 0.25  # seconds without an update, after which nothing may be drawn. The mod's limit is 0.2
SURE_CONE = 60.0  # degrees from the view's middle. The mod reads skeletons out to 75
SURE_FIGURES = 36  # with 12 reads a frame, so many are read every third frame


@dataclass(slots=True)
class Seen:
    """One NPC of a step: how it was fed, and what the mod's head reader made of it."""
    id: int
    fed: int
    head_fail: int
    head: tuple
    rays: dict  # joint -> flat results, empty when no ray was cast


@dataclass(slots=True)
class Figure:
    id: int
    age: int
    was_read: bool
    last_read: int
    drawable: bool
    present: int
    joints: tuple  # 48 numbers

    def joint(self, number: int) -> tuple:
        return self.joints[3 * number:3 * number + 3]


@dataclass(slots=True)
class Step:
    sequence: int
    flags: int
    aim_held: int
    phase: int
    head_source: int
    target: int
    probe_count: int
    fails: int
    lines: int
    camera_position: tuple
    camera_forward: tuple
    player: tuple
    gain: tuple
    npcs: list = field(default_factory=list)
    feet: dict = field(default_factory=dict)
    figures: list = field(default_factory=list)


def read_steps(data: bytes):
    at = 0

    def take(layout: struct.Struct) -> tuple:
        nonlocal at
        values = layout.unpack_from(data, at)
        at += layout.size
        return values

    while at < len(data):
        v = take(STEP)
        step = Step(*v[:6], v[9], v[10], v[11], v[13:16], v[16:19], v[19:22], v[27:30])
        for _ in range(v[6]):
            number, fed, fail, x, y, z, joints = take(NPC)
            rays = {ray[0]: ray[1:] for ray in (take(RAY_JOINT) for _ in range(joints))}
            step.npcs.append(Seen(number, fed, fail, (x, y, z), rays))
        for _ in range(v[7]):
            number, *foot = take(SEEN)
            step.feet[number] = foot
        for _ in range(v[8]):
            f = take(FIGURE)
            step.figures.append(Figure(f[0], f[1], bool(f[2]), f[3], bool(f[4]), f[5], f[6:]))
        yield step


def dot(a, b) -> float:
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def cross(a, b) -> tuple:
    return a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]


def minus(a, b) -> tuple:
    return a[0] - b[0], a[1] - b[1], a[2] - b[2]


def angle_between(a, b) -> float:
    return math.degrees(math.atan2(math.hypot(*cross(a, b)), dot(a, b)))


def carried_along(point: tuple, before: Npc, now: Npc) -> tuple:
    """Where a point on an NPC is after he moved and turned, if his pose stayed the same."""
    x, y, z = before.axes[:3], before.axes[3:6], before.axes[6:]
    offset = minus(point, before.position)
    volume = dot(x, cross(y, z))
    local = dot(offset, cross(y, z)) / volume, dot(offset, cross(z, x)) / volume, dot(offset, cross(x, y)) / volume
    return tuple(now.position[i] + sum(local[k] * now.axes[3 * k + i] for k in range(3)) for i in range(3))


class Check:
    """One thing that has to match."""

    def __init__(self, name: str, unit: str = "", scale: float = 1.0, limit: float = 0.0):
        self.name, self.unit, self.scale, self.limit = name, unit, scale, limit
        self.count = 0  # how often there was something to compare
        self.worst = 0.0
        self.wrong: Counter[str] = Counter()
        self.first: dict[str, int] = {}

    def expect(self, good: bool, problem: str, frame: int):
        self.count += 1
        if not good:
            self.wrong[problem] += 1
            self.first.setdefault(problem, frame)

    def near(self, off: float, problem: str, frame: int):
        self.worst = max(self.worst, off)
        self.expect(off <= self.limit, problem, frame)  # also wrong when it isn't a number

    @property
    def is_good(self) -> bool:
        return not self.wrong

    def text(self) -> str:
        most = f", at most {self.worst * self.scale:.3f} {self.unit} off" if self.unit else ""
        wrong = "; ".join(f"{problem}: {count:,} times, first in frame {self.first[problem]}" for problem, count in self.wrong.items())
        return f"{self.name}: {self.count:,} compared{most}" + (f". WRONG  {wrong}" if wrong else "")


class Comparison:
    """Everything the mod reads, frame by frame. Knows the mod's settings only through is_wide."""

    def __init__(self, header: dict[str, str], camera: str, is_wide: bool):
        fails = header["bone_fails"].split(",")
        self.busy, self.implausible, self.chest_missing = (fails.index(name) for name in ("pose busy", "implausible offset", "chest ID missing"))
        self.camera_mode = camera
        self.esp_range, self.skeleton_range = (200.0, 100.0) if is_wide else (60.0, 40.0)
        self.steps = Check("every frame played, the mod's update only while the game ran")
        self.camera = Check("the camera", "deg", 1, MAX_ANGLE_OFF if camera == "recorded" else MAX_DRIFT)
        self.places = Check("where the camera and 47 are", "mm", 1000, MAX_OFF)
        self.lists = Check("the NPCs in range, by who they are and where", "mm", 1000, MAX_OFF)
        self.heads = Check("heads", "mm", 1000, MAX_OFF)
        self.failures = Check("failed reads stay failures")
        self.joints = Check("skeleton joints", "mm", 1000, MAX_OFF)
        self.held = Check("joints of poses the mod held for up to 3 frames", "mm", 1000, MAX_OFF)
        self.complete = Check("everyone with a recorded skeleton in view has one")
        self.clears = Check("nothing is left from before a scene clear")
        self.rays = Check("ray results, and none where no ray was cast")
        self.pauses = Check("nothing drawn once a pause has lasted")
        self.history: deque[dict[int, Npc]] = deque(maxlen=POSE_LIFE + 1)  # the last updates' NPCs in this scene, the newest last
        self.scene = None
        self.last_update = -math.inf
        self.last_forward = None
        self.turned = 0.0
        self.caught_up: list[int] = []
        self.fed = Counter()
        self.updates = self.held_views = self.lists_seen = self.figures_shown = 0

    @property
    def checks(self) -> list[Check]:
        """Those that had something to compare."""
        return [value for value in vars(self).values() if isinstance(value, Check) and value.count]

    @property
    def is_good(self) -> bool:
        return all(check.is_good for check in self.checks)

    def add(self, frame: Frame, step: Step | None):
        number = frame.sequence
        is_playing = bool(frame.flags & PLAYING)
        self.steps.expect(step is not None and step.sequence == number, "a frame is missing", number)
        if step is None or step.sequence != number:
            return
        self.steps.expect(bool(step.flags & UPDATE_RAN) == is_playing, "the update ran in a pause, or didn't in play", number)
        self.steps.expect(bool(step.flags & VIEW_HELD) != is_playing, "a held camera without its label", number)
        self.held_views += bool(step.flags & VIEW_HELD)
        is_new_scene = self.scene not in (None, frame.scene)
        self.scene = frame.scene
        if is_new_scene:
            self.history.clear()
        if not is_playing:
            if frame.time - self.last_update > DRAWING_ENDS:
                self.pauses.expect(step.lines == 0, "still drawn", number)
            self.last_forward = None
            return
        self.updates += 1
        self.last_update = frame.time
        self.lists_seen += len(step.feet)
        self.figures_shown += sum(figure.drawable for figure in step.figures)
        npcs = {npc.id: npc for npc in frame.npcs}
        is_first_of_scene = not self.history and self.updates > 1
        self.history.append(npcs)
        self.check_view(frame, step)
        self.check_list(frame, step, npcs)
        self.check_npcs(frame, step, npcs)
        self.check_figures(frame, step, npcs)
        if is_first_of_scene:
            self.check_clear(step, number)

    def check_view(self, frame: Frame, step: Step):
        if not frame.flags & CAMERA or not frame.flags & PLAYER:
            self.last_forward = None
            return
        forward = tuple(-v for v in frame.camera[6:9])
        self.turned += angle_between(self.last_forward, forward) if self.last_forward else 0
        self.last_forward = forward
        self.places.near(math.dist(step.player, frame.player[9:]), "47 somewhere else", frame.sequence)
        self.steps.expect(bool(step.flags & CAMERA_MODELLED) == (self.camera_mode != "recorded"), "a made-up camera without its label", frame.sequence)
        if self.camera_mode == "steered":
            return
        if step.flags & CAUGHT_UP:
            self.caught_up.append(frame.sequence)
        self.camera.near(angle_between(step.camera_forward, forward), "looks somewhere else", frame.sequence)
        if self.camera_mode == "recorded":
            self.places.near(math.dist(step.camera_position, frame.camera[9:]), "camera somewhere else", frame.sequence)

    def check_list(self, frame: Frame, step: Step, npcs: dict[int, Npc]):
        self.lists.expect(step.probe_count == len(npcs), "another number of NPCs", frame.sequence)
        for npc in npcs.values():
            distance = math.dist(npc.position, frame.player[9:])
            if abs(distance - self.esp_range) > RANGE_EDGE:
                self.lists.expect((npc.id in step.feet) == (npc.alive and distance < self.esp_range), "somebody missing, or too many", frame.sequence)
        for number, foot in step.feet.items():
            off = math.dist(foot, npcs[number].position) if number in npcs else math.nan
            self.lists.near(off, "an NPC somewhere else", frame.sequence)

    def expected_read(self, npc: Npc) -> int:
        """What the mod has to say about this NPC's skeleton. 0 is a good read."""
        if npc.head is None:
            return npc.head_fail if npc.head_fail in (self.busy, self.implausible) else self.busy
        return 0 if CHEST in npc.joints else self.chest_missing

    def expected_label(self, npc: Npc) -> int:
        if npc.head is None:
            return SAME_FAILURE if npc.head_fail in (self.busy, self.implausible) else OTHER_FAILURE
        return SKELETON if npc.joints else HEAD_ONLY

    def check_npcs(self, frame: Frame, step: Step, npcs: dict[int, Npc]):
        rays = {ray.id: {joint: tuple(v for r in results for v in (r.distance, r.kind, r.layer, r.npc, r.thing)) for joint, results in ray.joints.items()}
                for ray in frame.rays}
        for seen in step.npcs:
            npc = npcs[seen.id]
            self.fed[seen.fed] += 1
            self.steps.expect(seen.fed == self.expected_label(npc), "wrongly labelled", frame.sequence)
            self.rays.expect(seen.rays == rays.get(npc.id, {}) and bool(seen.rays) == (npc.ray_state == TESTED), "other rays", frame.sequence)
            if npc.head is None:
                self.failures.expect(seen.head_fail == self.expected_read(npc), "a head that wasn't read", frame.sequence)
            else:
                self.heads.near(math.dist(seen.head, npc.head) if seen.head_fail == 0 else math.nan, "a head not read or elsewhere", frame.sequence)

    def check_figures(self, frame: Frame, step: Step, npcs: dict[int, Npc]):
        for figure in step.figures:
            npc = npcs.get(figure.id)
            if not npc:
                self.lists.expect(False, "a skeleton of somebody who isn't there", frame.sequence)
                continue
            if figure.was_read:
                expected = self.expected_read(npc)
                (self.failures if expected else self.joints).expect(figure.last_read == expected, "a skeleton read went otherwise", frame.sequence)
            if figure.drawable:
                self.check_pose(frame.sequence, figure, npc)
        self.check_complete(frame, step, npcs)

    def check_pose(self, number: int, figure: Figure, npc: Npc):
        check = self.held if figure.age else self.joints
        source = self.history[-1 - figure.age].get(figure.id) if figure.age < len(self.history) else None
        if not source or not source.joints:
            check.expect(False, "a pose nobody recorded", number)
            return
        check.expect(figure.present == sum(1 << joint for joint in source.joints), "other joints", number)
        for joint, position in source.joints.items():
            place = carried_along(position, source, npc) if figure.age else position
            check.near(math.dist(figure.joint(joint), place), "a joint somewhere else", number)

    def check_complete(self, frame: Frame, step: Step, npcs: dict[int, Npc]):
        if len(self.history) <= POSE_LIFE or len(step.figures) > SURE_FIGURES:
            return
        shown = {figure.id for figure in step.figures if figure.drawable}
        for npc in npcs.values():
            if not npc.alive or math.dist(npc.position, frame.player[9:]) > min(self.esp_range, self.skeleton_range) - RANGE_EDGE:
                continue
            was_there = all(npc.id in then and then[npc.id].alive and CHEST in then[npc.id].joints and self.in_view(then[npc.id], step) for then in self.history)
            if was_there:
                self.complete.expect(npc.id in shown, "no skeleton", frame.sequence)

    @staticmethod
    def in_view(npc: Npc, step: Step) -> bool:
        x, y, z = npc.position
        return angle_between(minus((x, y, z + 1), step.camera_position), step.camera_forward) < SURE_CONE

    def check_clear(self, step: Step, number: int):
        read_now = [figure for figure in step.figures if figure.was_read]
        self.clears.expect(not any(figure.age for figure in step.figures), "an old pose", number)
        self.clears.expect(step.fails <= len(read_now), "old failures still counted", number)


class CameraModelCheck:
    """camera=mouse: how well the recorded mouse alone gives the recorded camera."""

    def __init__(self, comparison: Comparison):
        self.comparison = comparison

    @property
    def stretches(self) -> list[tuple[int, int]]:
        out: list[list[int]] = []
        for number in self.comparison.caught_up:
            if out and number - out[-1][1] <= 20:
                out[-1][1] = number
            else:
                out.append([number, number])
        return [tuple(pair) for pair in out]

    def text(self) -> str:
        c = self.comparison
        found = f"the recorded mouse gives the recorded camera: {c.updates:,} frames, {c.turned:,.0f} degrees turned, at most {c.camera.worst:.3f} deg off"
        if c.caught_up:
            places = ", ".join(f"{a}-{b}" if a != b else str(a) for a, b in self.stretches)
            found += f". Put back on the recorded one in {len(c.caught_up)} frames where something else moved it: {places}"
        return found
