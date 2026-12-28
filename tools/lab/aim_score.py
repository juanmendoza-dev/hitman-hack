"""How good the aim was in one press. Works on the camera of the replay and the recorded heads, never on what the mod says about itself.

On the head: the crosshair's line passes within HEAD_RADIUS of the middle of the head. As an angle that is asin(radius / distance),
0.57 degrees at 10 m and 0.11 at 50 m. An assumption: the recording has the head joint, not the head's shape, and no shot is fired.
"""
import math
import struct
from dataclasses import dataclass

from recording import NO_NPC, Frame
from replay_aim import CALIBRATING, TRACKING
from replay_compare import angle_between, cross, dot, minus
from aim_presses import ENOUGH_TIME, Press, aim_point, nearest_in_reach

AIM = struct.Struct("<I2BH3f3f3f")  # AimOut in replay.cpp
STOPPED = 5  # AimbotPhase

HEAD_RADIUS = 0.10  # metres. docs/specs/head-position-research.md: "a head is about 0.2 m across". Not from the game's data
STAY = 0.2  # seconds without a break before it counts as staying there
SETTLED = 0.2  # seconds after the tracking of somebody began
NEVER = math.inf


@dataclass(slots=True)
class AimStep:
    """One frame of a dump written with dump=aim."""
    sequence: int
    held: int
    phase: int
    target: int
    camera_position: tuple
    camera_forward: tuple
    gain: tuple  # to the side and up, and the zoom they are for. NaN: none


def read_aim(data: bytes) -> list[AimStep]:
    return [AimStep(*v[:4], v[4:7], v[7:10], v[10:13]) for v in AIM.iter_unpack(data)]


@dataclass(slots=True)
class Sample:
    """One frame of the press, seen from outside."""
    time: float
    lasts: float  # seconds until the next frame
    target: int | None  # whom the aimbot has, None: nobody
    is_tracking: bool = False
    is_dead: bool = False
    dies_next: bool = False  # he is alive here and dead in the next frame
    miss: float | None = None  # metres between the crosshair's line and the middle of his head. None: not recorded
    offset: tuple = (0.0, 0.0)  # from the crosshair to the head, metres to the right and up
    next_since: float | None = None  # when he dies next: when somebody else was within reach of where he died. None: nobody was

    @property
    def is_on(self) -> bool:
        return self.miss is not None and not self.is_dead and self.miss <= HEAD_RADIUS


def look(point: tuple, step: AimStep) -> tuple[float, tuple]:
    """How far the crosshair's line passes from a point, and in which direction the point is."""
    to = minus(point, step.camera_position)
    distance, angle = math.hypot(*to), angle_between(to, step.camera_forward)
    miss = distance * math.sin(math.radians(min(angle, 90.0)))  # behind the camera: as far as it is away
    f = step.camera_forward
    side = math.hypot(f[0], f[1]) or 1.0
    right = f[1] / side, -f[0] / side, 0.0
    up = cross(right, f)
    x, y = dot(to, right), dot(to, up)
    size = math.hypot(x, y) or 1.0
    return miss, (x / size * miss, y / size * miss)


def samples_of(press: Press, frames: dict[int, Frame], steps: list[AimStep], killed: int | None = None) -> list[Sample]:
    """killed: who dies at the press's kill_frame without having done so in the recording."""
    def find(number: int, who: int):
        frame = frames.get(number)
        return next((npc for npc in frame.npcs if npc.id == who), None) if frame else None

    def is_dead(npc, number: int) -> bool:
        return npc is not None and (not npc.alive or (npc.id == killed and number >= press.kill_frame))

    out = []
    for step in steps:
        if not press.first <= step.sequence <= press.last:
            continue
        frame, after = frames[step.sequence], frames.get(step.sequence + 1)
        sample = Sample(frame.time, after.time - frame.time if after else 0.0, None)
        out.append(sample)
        if step.phase not in (CALIBRATING, TRACKING) or step.target == NO_NPC:
            continue
        sample.target, sample.is_tracking = step.target, step.phase == TRACKING
        npc = find(step.sequence, step.target)
        sample.is_dead = is_dead(npc, step.sequence)
        sample.dies_next = not sample.is_dead and is_dead(find(step.sequence + 1, step.target), step.sequence + 1)
        if npc and npc.head:
            sample.miss, sample.offset = look(aim_point(npc), step)
        if npc and sample.dies_next:
            later = (frames[number] for number in range(step.sequence + 1, press.last + 1) if number in frames)
            sample.next_since = next((f.time for f in later if frames[press.last].time - f.time >= ENOUGH_TIME
                                      and nearest_in_reach(f, aim_point(npc), npc.id) is not None), None)
    return out


@dataclass(slots=True)
class Score:
    """Times in seconds, lengths in metres. None: this press can't say. NEVER: it had the chance and didn't."""
    first_target: int | None = None
    first_on: float | None = None
    stays_on: float | None = None
    overshoot: float | None = None
    share_of_lock: float | None = None
    share_of_press: float | None = None
    settled_miss: float | None = None
    next_head: float | None = None
    never_there: bool | None = None
    stopped: bool = False
    dropped_gain: bool = False
    words: str = ""  # why it stopped, in the mod's words
    problem_frame: int = 0
    view: tuple = ()  # the camera in the press's first frame, before the mod can have turned it
    start_gain: tuple = ()  # what the mod has in that frame. Empty: none


def middle(weighted: list[tuple[float, float]]) -> float | None:
    """The median, each value weighted by how long it lasted."""
    half, so_far = sum(weight for _, weight in weighted) / 2, 0.0
    for value, weight in sorted(weighted):
        so_far += weight
        if so_far >= half:
            return value
    return None


def staying(samples: list[Sample], at: int) -> int | None:
    """Index of the sample that completes STAY on the same head from this one on."""
    for i in range(at, len(samples)):
        is_unknown = samples[i].miss is None and not samples[i].is_dead  # one missing head doesn't say that he was missed
        if samples[i].target != samples[at].target or not (samples[i].is_on or is_unknown):
            return None
        if samples[i].time - samples[at].time >= STAY:
            return i
    return None


def first_stay(samples: list[Sample]) -> tuple[int, int] | None:
    """Where the crosshair came onto a head to stay, and where that was sure."""
    for i, sample in enumerate(samples):
        starts = sample.is_on and (i == 0 or not samples[i - 1].is_on or samples[i - 1].target != sample.target)
        if starts and (end := staying(samples, i)) is not None:
            return i, end
    return None


def overshoot(samples: list[Sample], until: int) -> float | None:
    """How far the crosshair went past the middle of the first target's head, along the way it came."""
    start = next((i for i, sample in enumerate(samples) if sample.is_tracking and sample.miss is not None), None)
    if start is None or samples[start].is_on:
        return None
    x, y = samples[start].offset
    size = math.hypot(x, y)
    past = 0.0
    for sample in samples[start:until + 1]:
        if sample.target != samples[start].target or sample.is_dead:
            break
        if sample.miss is not None:
            past = max(past, -(sample.offset[0] * x + sample.offset[1] * y) / size)
    return past


def settled(samples: list[Sample]) -> float | None:
    """The typical miss from SETTLED after the tracking of each target began."""
    out, target, since = [], None, 0.0
    for sample in samples:
        if not sample.is_tracking or sample.is_dead:
            target = None
            continue
        if sample.target != target:
            target, since = sample.target, sample.time
        if sample.miss is not None and sample.time - since > SETTLED:
            out.append((sample.miss, sample.lasts))
    return middle(out)


def next_head(samples: list[Sample]) -> float | None:
    """From the first death of whom the aimbot had, to being on somebody else's head. None: nobody died, or nobody else was near."""
    last_alive = next((i for i, sample in enumerate(samples[:-1]) if sample.dies_next), None)
    if last_alive is None or samples[last_alive].next_since is None:
        return None
    dead, since = samples[last_alive].target, samples[last_alive].next_since
    return next((max(0.0, sample.time - since) for sample in samples[last_alive + 1:] if sample.is_on and sample.target != dead), NEVER)


def score(press: Press, samples: list[Sample], steps: list[AimStep], words: str = "") -> Score:
    held = [step for step in steps if press.first <= step.sequence <= press.last]
    out = Score(words=words, view=(*held[0].camera_position, *held[0].camera_forward), start_gain=held[0].gain if math.isfinite(held[0].gain[0]) else ())
    out.first_target = next((sample.target for sample in samples if sample.target is not None), None)
    out.stopped = any(step.phase == STOPPED for step in held)
    lost = next((step.sequence for before, step in zip(held, held[1:]) if math.isfinite(before.gain[0]) and not math.isfinite(step.gain[0])), 0)
    out.dropped_gain = lost > 0
    out.problem_frame = next((step.sequence for step in held if step.phase == STOPPED), lost)
    out.next_head = next_head(samples)
    if press.somebody_since is None:
        return out

    since = press.somebody_since
    after = lambda i: max(0.0, samples[i].time - since)
    first = next((i for i, sample in enumerate(samples) if sample.is_on), None)
    stay = first_stay(samples)
    out.first_on = NEVER if first is None else after(first)
    out.stays_on = NEVER if stay is None else after(stay[0])
    out.never_there = first is None
    if first is not None:  # one that never got there didn't stop in time either
        out.overshoot = overshoot(samples, stay[1] if stay else len(samples) - 1)
    out.settled_miss = settled(samples)
    on_head = sum(sample.lasts for sample in samples if sample.is_on)
    locked = sum(sample.lasts for sample in samples if sample.target is not None and (sample.miss is not None or sample.is_dead))
    out.share_of_lock = on_head / locked if locked else None
    out.share_of_press = on_head / (samples[-1].time + samples[-1].lasts - since)
    return out
