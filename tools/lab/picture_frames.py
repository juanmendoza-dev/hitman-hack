"""Pictures from the recordings: which frames are worth one, and how they are drawn. Nothing of this goes into the repo."""
import math
from pathlib import Path

from picture import Picture, read_shot, take
from recording import PLAYING, Frame, Recording
from replay import Player, PlayError

PER_CLIP = 4
LOOK_EVERY = 60  # frames, about half a second: what is tried when looking for a full one
WARM_UP = 30  # frames played before the picture. The mod reads 12 skeletons a frame
BOX_RANGE, SKELETON_RANGE = 60.0, 40.0  # the mod's own settings
EDGE = 0.9  # of the way from the middle of the screen to its edge


def people_in_view(frame: Frame) -> int:
    """How many living NPCs in the skeletons' range stand well inside the picture."""
    if not frame.flags & PLAYING or frame.projection[1] <= 0:
        return 0
    right, up, back, position = (frame.camera[i:i + 3] for i in range(0, 12, 3))
    seen = 0
    for npc in frame.npcs:
        to = [a - b for a, b in zip(npc.position, position)]
        x, y, depth = (sum(a * b for a, b in zip(to, axis)) * sign for axis, sign in ((right, 1), (up, 1), (back, -1)))
        seen += (npc.alive and 1 < depth < SKELETON_RANGE and abs(x * frame.projection[0]) < EDGE * depth
                 and abs(y * frame.projection[1]) < EDGE * depth)
    return seen


def full_frames(recording: Recording) -> list[int]:
    """The fullest frame of each quarter of the recording."""
    numbers = [sequence for sequence, *_ in recording.frame_chunks][WARM_UP::LOOK_EVERY]
    size = math.ceil(len(numbers) / PER_CLIP)
    best = (max(numbers[at:at + size], key=lambda n: people_in_view(next(recording.frames(n, n)))) for at in range(0, len(numbers), size))
    return [number for number in best if people_in_view(next(recording.frames(number, number)))]


def describe(frame: Frame) -> str:
    near = [npc for npc in frame.npcs if math.dist(npc.position, frame.player[9:12]) <= BOX_RANGE]
    dead = sum(not npc.alive for npc in near)
    return (f"{int(frame.time // 60)}:{frame.time % 60:04.1f}, frame {frame.sequence}. {len(near) - dead} living NPCs within {BOX_RANGE:.0f} m of 47, "
            f"{people_in_view(frame)} of them in view and near enough for a skeleton" + (f", {dead} dead" if dead else "") + ".")


def clip_pictures(program: Path, clips: list[Path], frames: list[int] | None):
    """Name and picture, one after the other."""
    for clip in clips:
        recording = Recording(clip)
        for number in frames or full_frames(recording):
            frame = next(recording.frames(number, number), None)
            if frame is None:
                raise PlayError(f"{clip.name} has no frame {number}")
            data, _ = Player(program, clip, max(number - WARM_UP, 1), number).play("shot", "dump=shot")
            picture = take(read_shot(data.decode()))
            picture.what = describe(frame)
            yield f"{clip.stem}-{number}", picture
