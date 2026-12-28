"""Which moments of a recording scores.py presses the aimbot's button in, and who is there to aim at.

Everything here comes from the recording alone, so two builds of the mod always get the same presses.
"""
import math
from collections import Counter
from dataclasses import dataclass, field
from itertools import groupby

from recording import AIM_BUTTON, CAMERA, PLAYER, PLAYING, Frame, Npc, Recording
from replay_aim import AIM_RANGE, OVER_THE_JOINT, TURN_PER_UNIT_AND_FOV
from replay_compare import angle_between, minus

LEAD_IN = 1.0  # seconds played before a press, for the mod's memory of the mouse and of shots
MIN_LEAD_IN = 5  # frames, when a pause or a new scene was shortly before
AIM_CONE = 15.0  # degrees around the crosshair, the mod's own setting for whom it may lock
MIN_DISTANCE = 1.5  # metres. The mod leaves alone who is nearer to 47, or not that much farther from the camera than 47's head
OVER_THE_FEET = 1.65  # metres, where a head is when it wasn't recorded
OTHER_CAMERA = 10.0  # metres from the camera to 47. In play it is about 4, further away it is a cutscene's
STEADY_ZOOM = 0.01  # share the zoom may change during a scripted press
ENOUGH_TIME = 0.5  # seconds. Somebody who comes within reach later than this before the end can't be asked for
KILL_AFTER = 0.8  # seconds from the start of the aim to a staged death
USER_GAIN, USER_FOV, USER_UREF = -0.0430, 25.0, 17.0  # in the user's own ini on 2026-12-27


@dataclass(frozen=True)
class Rounds:
    """Scripted presses: from start to start + held in every round, in seconds. The same as aim=often in replay.cpp."""
    every: float = 2.5
    start: float = 0.8
    held: float = 1.7

    def number(self, time: float) -> int | None:
        """Which round's press this moment is in. A press may reach into the next round."""
        number = math.floor(round((time - self.start) / self.every, 9))
        return number if 0 < time - self.start - number * self.every < self.held else None


@dataclass
class Press:
    first: int  # the first and the last frame with the button held
    last: int
    lead_in: int  # the frame the replay starts with
    is_own: bool  # by the user, in the game. Else scripted
    time: float  # of the first frame, seconds
    gain: float  # what the mod starts with, degrees per unit, and the zoom it is for
    fov: float
    # Filled in by find_people.
    somebody_since: float | None = None  # when the first NPC came within reach, in the clip's time. None: nobody did
    victim: int | None = None  # who was nearest to the crosshair then, for the staged death
    kill_frame: int = 0


@dataclass
class PressList:
    presses: list[Press] = field(default_factory=list)
    left_out: Counter = field(default_factory=Counter)  # why -> how many scripted rounds


def in_play(frame: Frame) -> bool:
    return frame.flags & (PLAYING | CAMERA | PLAYER) == PLAYING | CAMERA | PLAYER


def lead_in(frames: list[Frame], at: int) -> int:
    """Index of the first frame to play before the press at this one."""
    first = at
    while first > 0 and in_play(frames[first - 1]) and frames[first - 1].scene == frames[at].scene and frames[at].time - frames[first - 1].time <= LEAD_IN:
        first -= 1
    return first


def problem_with(held: list[Frame], rounds: Rounds, own: list[tuple[int, int]]) -> str:
    """Why this scripted round can't be scored."""
    if any(first <= held[-1].sequence and last >= held[0].sequence for first, last in own):
        return "during a press of your own"
    if not all(map(in_play, held)):
        return "a pause or loading in it"
    if len({frame.scene for frame in held}) > 1:
        return "a new scene in it"
    if any(math.dist(frame.camera[9:], frame.player[9:]) > OTHER_CAMERA for frame in held):
        return "a cutscene camera"
    if held[-1].time - held[0].time < rounds.held * 0.9:
        return "cut off by the end of the clip"
    zooms = [frame.fov for frame in held]
    return "the zoom changes in it" if max(zooms) - min(zooms) > STEADY_ZOOM * zooms[0] else ""


def list_presses(recording: Recording, rounds: Rounds = Rounds(), first: int = 1, last: float = math.inf) -> PressList:
    """The user's own presses, then the scripted ones, in frames first to last."""
    frames = [frame for frame in recording.heads() if first <= frame.sequence <= last]
    index = {frame.sequence: i for i, frame in enumerate(frames)}
    out = PressList()

    def add(held: list[Frame], is_own: bool, gain: float, fov: float) -> bool:
        start = lead_in(frames, index[held[0].sequence])
        if index[held[0].sequence] - start < MIN_LEAD_IN:
            return False
        out.presses.append(Press(held[0].sequence, held[-1].sequence, frames[start].sequence, is_own, held[0].time, gain, fov))
        return True

    own = [list(group) for held, group in groupby(frames, lambda f: bool(f.flags & AIM_BUTTON) and in_play(f)) if held]
    for held in own:
        if not add(held, True, USER_GAIN, USER_FOV):
            out.left_out["your own, right after a pause"] += 1
    spans = [(held[0].sequence, held[-1].sequence) for held in own]

    numbers = {number for frame in frames if (number := rounds.number(frame.time)) is not None}
    if rounds.held > rounds.every:
        numbers |= set(range(min(numbers), max(numbers) + 1))
    for number in sorted(numbers):
        begin = rounds.start + number * rounds.every
        held = [frame for frame in frames if begin < frame.time < begin + rounds.held]
        problem = problem_with(held, rounds, spans)
        if not problem and not add(held, False, TURN_PER_UNIT_AND_FOV * held[0].fov, held[0].fov):
            problem = "right after a pause or a new scene"
        if problem:
            out.left_out[problem] += 1
    return out


def aim_point(npc: Npc) -> tuple:
    """The middle of the head, as far as the recording knows it."""
    x, y, z = npc.head or (*npc.position[:2], npc.position[2] + OVER_THE_FEET - OVER_THE_JOINT)
    return x, y, z + OVER_THE_JOINT


def nearest_in_reach(frame: Frame, around: tuple | None = None, without: int | None = None) -> int | None:
    """Who the button should lock in this frame, by the mod's own rules and from the recorded camera's place.
    around: the point the camera looks at. By default it looks where it did in the recording."""
    place = frame.camera[9:]
    forward = minus(around, place) if around else tuple(-v for v in frame.camera[6:9])
    x, y, z = frame.player[9:]
    behind_47 = math.dist((x, y, z + OVER_THE_FEET), place) + MIN_DISTANCE
    near = [(angle_between(minus(aim_point(npc), place), forward), npc.id) for npc in frame.npcs
            if npc.alive and npc.id != without and MIN_DISTANCE <= math.dist(npc.position, (x, y, z)) <= AIM_RANGE and math.dist(aim_point(npc), place) >= behind_47]
    angle, who = min(near, default=(math.inf, None))
    return who if angle <= AIM_CONE else None


def find_people(press: Press, frames: list[Frame]):
    """frames: at least those of the press."""
    held = [frame for frame in frames if press.first <= frame.sequence <= press.last]
    for frame in held:
        press.victim = nearest_in_reach(frame)
        if press.victim is not None:
            press.somebody_since = frame.time
            break
    if press.somebody_since is None or held[-1].time - press.somebody_since < ENOUGH_TIME:
        press.somebody_since = press.victim = None
        return
    later = [frame.sequence for frame in held if frame.time - press.somebody_since >= KILL_AFTER]
    enough_left = later and held[-1].time - press.somebody_since - KILL_AFTER >= ENOUGH_TIME
    press.victim, press.kill_frame = (press.victim, later[0]) if enough_left else (None, 0)
