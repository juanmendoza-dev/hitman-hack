"""What the aimbot did in a replay with camera=steered, measured against the recorded heads. Not a score: the NPCs don't react."""
import math
from collections import Counter
from dataclasses import dataclass

from recording import PLAYING, Frame
from replay_compare import NOBODY, Step, angle_between, minus

CALIBRATING, TRACKING = 2, 3  # AimbotPhase
TURN_PER_UNIT_AND_FOV = -0.06875 / 40  # as measured in the clips, see replay.cpp
OVER_THE_JOINT = 0.06  # metres, the mod aims this much over the head joint
AIM_RANGE = 50.0
SETTLE_TIME = 0.2  # seconds after a lock before the aim is measured
EXPECTED_STOPS = ("right mouse released", "game updates paused")  # in the mod's words, no problem of its own


@dataclass
class Lock:
    target: int
    time: float


class AimReport:
    def __init__(self, stops: list[tuple[int, str]]):
        self.stops = [(frame, words) for frame, words in stops if not any(known in words for known in EXPECTED_STOPS)]
        self.presses = 0
        self.locks: list[Lock] = []
        self.ends = Counter()
        self.off: list[float] = []  # degrees off the aim point over the recorded head, once settled
        self.settled = set()  # which locks got that far
        self.gain = (math.nan,) * 3
        self.lock: Lock | None = None
        self.was_held = False

    def add(self, frame: Frame, step: Step):
        self.presses += step.aim_held and not self.was_held
        self.was_held = bool(step.aim_held)
        npcs = {npc.id: npc for npc in frame.npcs}
        target = step.target if step.phase in (CALIBRATING, TRACKING) and frame.flags & PLAYING else NOBODY
        if self.lock and target != self.lock.target:
            self.ends[self.why_it_ended(frame, step, npcs.get(self.lock.target))] += 1
            self.lock = None
        if target != NOBODY and not self.lock:
            self.lock = Lock(target, frame.time)
            self.locks.append(self.lock)
        if self.lock and step.phase == TRACKING:
            self.gain = step.gain
        if self.lock and step.phase == TRACKING and frame.time - self.lock.time > SETTLE_TIME:
            self.measure(step, npcs.get(target))

    def why_it_ended(self, frame: Frame, step: Step, npc) -> str:
        if not step.aim_held:
            return "button released"
        if not frame.flags & PLAYING:
            return "the game paused"
        if npc is None:
            return "the NPC left the recording, not the game"
        if not npc.alive:
            return "the NPC died"
        return "too far away" if math.dist(npc.position, frame.player[9:]) > AIM_RANGE else "let go by the mod"

    def measure(self, step: Step, npc):
        if npc is None or npc.head is None:
            return
        x, y, z = npc.head
        self.settled.add(len(self.locks))
        self.off.append(angle_between(minus((x, y, z + OVER_THE_JOINT), step.camera_position), step.camera_forward))

    def share(self, part: float) -> float:
        values = sorted(self.off)
        return values[min(int(len(values) * part), len(values) - 1)] if values else math.nan

    @property
    def gain_off(self) -> float:
        """How far the mod's gain is from the one the clips were measured at, as a share. NaN: the mod has none."""
        yaw, pitch, fov = self.gain
        real = TURN_PER_UNIT_AND_FOV * fov
        return max(abs(yaw / real - 1), abs(pitch / real - 1)) if fov else math.nan
