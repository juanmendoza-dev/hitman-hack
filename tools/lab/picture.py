"""Turns what the mod drew in one frame (the text written by shot.h) into a picture, as the screen would show it.

A picture is a list of lines on the screen. The PNG file has the pixels and, in a chunk of its own, that list, so what is
compared (picture_compare.py) and what somebody sees when they open the file can't be two different things.
"""
import json
import math
import struct
import zlib
from dataclasses import dataclass

MOD, LAB, TEXT = "line", "lab", "text "  # kinds of items: the mod's lines, the lab's own drawing of the scene, and "text <letters>"
PLACES = 2  # decimals of a pixel
SIGNATURE = b"\x89PNG\r\n\x1a\n"
LINES_CHUNK = b"hitman-lab lines\0\0"  # keyword and compression method of the zTXt chunk
MARK_SIZE = 5  # pixels to each side. The game writes its marks in a font, about this large
MARKS = {  # the only texts the mod draws in a normal game, as strokes
    "x": [((-1, -1), (1, 1)), ((-1, 1), (1, -1))],
    "+": [((-1, 0), (1, 0)), ((0, -1), (0, 1))],
    "o": [((-1, -1), (1, -1)), ((1, -1), (1, 1)), ((1, 1), (-1, 1)), ((-1, 1), (-1, -1))],
}


class NotAPicture(Exception):
    """The file or the text isn't one of ours, or not a whole one."""


@dataclass(frozen=True, slots=True)
class Item:
    """A line on the screen, x to the right and y down. A text has both ends in its middle."""
    kind: str
    a: tuple[float, float]
    b: tuple[float, float]
    color_a: tuple[int, ...]  # red, green, blue, opacity, 0 to 255
    color_b: tuple[int, ...]


@dataclass
class Picture:
    width: int
    height: int
    what: str  # what it shows, in a sentence
    items: list[Item]  # in the order they were drawn


# ---- From the world to the screen ----

@dataclass
class Shot:
    width: int
    height: int
    what: str
    camera: list[float]  # 4 x 4, row vectors: world to clip space
    items: list[tuple]  # kind, end, end, colour, colour. World coordinates, except for texts


def read_shot(text: str) -> Shot:
    lines = text.splitlines()
    if len(lines) < 4 or lines[-1] != "end" or not lines[0].startswith("shot "):
        raise NotAPicture("the shot isn't whole")
    width, height = map(int, lines[0].split()[1:])
    shot = Shot(width, height, lines[1].removeprefix("what "), [float(v) for v in lines[2].split()[1:]], [])
    for line in lines[3:-1]:
        kind, *rest = line.split(" ")
        if kind == "text":
            x, y, *color = map(float, rest[:6])
            shot.items.append((TEXT + " ".join(rest[6:]), (x, y), (x, y), color, color))
        else:
            v = [float(value) for value in rest]
            shot.items.append((kind, v[:3], v[7:10], v[3:7], v[10:14]))
    return shot


def between(a, b, share: float) -> list[float]:
    return [x + (y - x) * share for x, y in zip(a, b)]


def clip(a, b) -> tuple[float, float] | None:
    """Which part of a line in clip space is on the screen and in front of the camera, as shares of its length."""
    start, stop = 0.0, 1.0
    # Inside: every one of these is 0 or more. The last but one is the near plane, depth runs from 1 there to 0 far away.
    sides = [lambda p: p[3] + p[0], lambda p: p[3] - p[0], lambda p: p[3] + p[1], lambda p: p[3] - p[1], lambda p: p[3] - p[2], lambda p: p[2]]
    for side in sides:
        from_a, from_b = side(a), side(b)
        if from_a < 0 and from_b < 0:
            return None
        if from_a < 0:
            start = max(start, from_a / (from_a - from_b))
        elif from_b < 0:
            stop = min(stop, from_a / (from_a - from_b))
    return (start, stop) if start < stop else None


def to_bytes(color) -> tuple[int, ...]:
    return tuple(round(min(max(value, 0.0), 1.0) * 255) for value in color)


def take(shot: Shot) -> Picture:
    """What the camera sees: every line projected, and cut where it leaves the screen or goes behind the camera."""
    m = shot.camera

    def to_clip_space(p):
        return [p[0] * m[i] + p[1] * m[4 + i] + p[2] * m[8 + i] + m[12 + i] for i in range(4)]

    def to_pixel(p):
        return round((1 + p[0] / p[3]) / 2 * shot.width, PLACES), round((1 - p[1] / p[3]) / 2 * shot.height, PLACES)

    picture = Picture(shot.width, shot.height, shot.what, [])
    for kind, a, b, color_a, color_b in shot.items:
        if kind.startswith(TEXT):
            place = round(a[0], PLACES), round(a[1], PLACES)
            picture.items.append(Item(kind, place, place, to_bytes(color_a), to_bytes(color_b)))
            continue
        a, b = to_clip_space(a), to_clip_space(b)
        if (seen := clip(a, b)) is None:
            continue
        ends = [(to_pixel(between(a, b, share)), to_bytes(between(color_a, color_b, share))) for share in seen]
        picture.items.append(Item(kind, ends[0][0], ends[1][0], ends[0][1], ends[1][1]))
    return picture


# ---- Pixels ----

def strokes(item: Item) -> list[Item]:
    """The lines to draw for an item. Letters that aren't one of the mod's marks become little boxes."""
    if not item.kind.startswith(TEXT):
        return [item]
    letters, (x, y) = item.kind.removeprefix(TEXT), item.a
    left = x - (len(letters) - 1) * MARK_SIZE * 1.5
    return [Item(item.kind, *((left + i * MARK_SIZE * 3 + dx * MARK_SIZE, y + dy * MARK_SIZE) for dx, dy in stroke), item.color_a, item.color_b)
            for i, letter in enumerate(letters) for stroke in MARKS.get(letter, MARKS["o"])]


def draw_line(pixels: bytearray, width: int, height: int, item: Item, scale: float):
    """One pixel wide and without smoothing, like the graphics card draws the mod's lines: one pixel per column, or per row
    for a steep line, wherever the line passes the middle of that column."""
    (ax, ay), (bx, by), color_a, color_b = item.a, item.b, item.color_a, item.color_b
    ax, ay, bx, by = ax * scale, ay * scale, bx * scale, by * scale
    is_steep = abs(by - ay) > abs(bx - ax)
    if is_steep:
        ax, ay, bx, by = ay, ax, by, bx
    if ax > bx:
        ax, ay, bx, by, color_a, color_b = bx, by, ax, ay, color_b, color_a
    length, across = (height, width) if is_steep else (width, height)
    is_plain = color_a == color_b and color_a[3] == 255
    slope = (by - ay) / (bx - ax) if bx > ax else 0.0
    for along in range(max(round_up(ax), 0), min(round_up(bx), length)):
        side = math.floor(ay + (along + 0.5 - ax) * slope)
        if not 0 <= side < across:
            continue
        at = 3 * (along * width + side if is_steep else side * width + along)
        if is_plain:
            pixels[at:at + 3] = bytes(color_a[:3])
            continue
        color = between(color_a, color_b, (along + 0.5 - ax) / (bx - ax))
        opacity = color[3] / 255
        for i in range(3):
            pixels[at + i] = round(color[i] * opacity + pixels[at + i] * (1 - opacity))


def round_up(value: float) -> int:
    """The first pixel whose middle is at or behind this place."""
    return math.ceil(value - 0.5)


def draw(picture: Picture, scale: float = 1.0) -> bytes:
    """Red, green and blue of every pixel, from the top left."""
    width, height = round(picture.width * scale), round(picture.height * scale)
    pixels = bytearray(3 * width * height)
    for item in picture.items:
        for stroke in strokes(item):
            draw_line(pixels, width, height, stroke, scale)
    return bytes(pixels)


# ---- The file ----

def chunk(name: bytes, data: bytes) -> bytes:
    return struct.pack(">I", len(data)) + name + data + struct.pack(">I", zlib.crc32(name + data))


def encode_png(width: int, height: int, pixels: bytes, *extra: bytes) -> bytes:
    rows = b"".join(b"\0" + pixels[at:at + 3 * width] for at in range(0, 3 * width * height, 3 * width))
    head = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    return SIGNATURE + chunk(b"IHDR", head) + b"".join(extra) + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b"")


def png_bytes(picture: Picture) -> bytes:
    items = [[i.kind, *i.a, *i.b, *i.color_a, *i.color_b] for i in picture.items]
    numbers = json.dumps({"what": picture.what, "items": items}, separators=(",", ":")).encode()
    return encode_png(picture.width, picture.height, draw(picture), chunk(b"zTXt", LINES_CHUNK + zlib.compress(numbers, 9)))


def read_png(data: bytes) -> tuple[Picture, bytes]:
    """The picture with its list of lines, and the pixels that are in the file. Only reads what png_bytes writes."""
    chunks, at = {}, len(SIGNATURE)
    while data.startswith(SIGNATURE) and at + 8 <= len(data):
        size = struct.unpack_from(">I", data, at)[0]
        chunks[data[at + 4:at + 8]] = data[at + 8:at + 8 + size]
        at += size + 12
    if not {b"IHDR", b"zTXt", b"IDAT", b"IEND"} <= chunks.keys() or not chunks[b"zTXt"].startswith(LINES_CHUNK):
        raise NotAPicture("not a picture of the lab, or saved again by another program")
    width, height = struct.unpack_from(">II", chunks[b"IHDR"])
    numbers = json.loads(zlib.decompress(chunks[b"zTXt"][len(LINES_CHUNK):]))
    items = [Item(v[0], tuple(v[1:3]), tuple(v[3:5]), tuple(v[5:9]), tuple(v[9:13])) for v in numbers["items"]]
    rows, step = zlib.decompress(chunks[b"IDAT"]), 3 * width + 1
    pixels = b"".join(rows[at + 1:at + step] for at in range(0, step * height, step))
    return Picture(width, height, numbers["what"], items), pixels
