"""Compares two pictures line by line, not pixel by pixel: the order of the lines doesn't matter then, and a line that is
missing under another one is noticed."""
import math
from collections import Counter, defaultdict
from dataclasses import dataclass, field

from picture import LAB, MOD, TEXT, Item, Picture

# Pixels an end may be off. Rounding moves it by about 0.01. The copies of a thick skeleton line are 1 pixel apart, so from
# half a pixel on one of them could pass for its neighbour.
MAX_OFF = 0.45
MAX_COLOR_OFF = 2  # of 255, in red, green, blue and opacity. Rounding makes 1, nobody sees 2
MOVED = 100  # pixels: further apart than this it is another line
CELL = 4  # pixels
GONE, NEW, CHANGED_COLOR, SAME = (255, 140, 0, 255), (60, 170, 255, 255), (255, 0, 255, 255), (70, 70, 70, 255)
THICKNESS = 3  # of what changed, in the difference picture


def distance(old: Item, new: Item) -> tuple[float, int]:
    """How far the ends are apart, the worse one, and the colours. A line counts the same from either end."""
    def one_way(a, b, color_a, color_b):
        off = max(math.dist(old.a, a), math.dist(old.b, b))
        return off, max(abs(x - y) for x, y in zip(old.color_a + old.color_b, color_a + color_b))

    return min(one_way(new.a, new.b, new.color_a, new.color_b), one_way(new.b, new.a, new.color_b, new.color_a))


def cell(item: Item, x: int = 0, y: int = 0) -> tuple:
    return item.kind, int((item.a[0] + item.b[0]) / 2 // CELL) + x, int((item.a[1] + item.b[1]) / 2 // CELL) + y


def match(old: list[Item], new: list[Item], candidates) -> tuple[list[tuple[Item, Item, float]], list[Item], list[Item]]:
    """Pairs each old item with a new one, the nearest first, each used once. The pairs, and what is left of both."""
    taken_old, taken_new, pairs = set(), set(), []
    for off, i, j in sorted(candidates):
        if i not in taken_old and j not in taken_new:
            taken_old.add(i)
            taken_new.add(j)
            pairs.append((old[i], new[j], off))
    return pairs, [o for i, o in enumerate(old) if i not in taken_old], [n for j, n in enumerate(new) if j not in taken_new]


def in_place(old: list[Item], new: list[Item], max_color_off: int):
    """Pairs that are in the same place. Only looks at neighbours: a crowd has over a thousand lines."""
    cells = defaultdict(list)
    for j, n in enumerate(new):
        cells[cell(n)].append(j)
    for i, o in enumerate(old):
        for j in (j for x in (-1, 0, 1) for y in (-1, 0, 1) for j in cells.get(cell(o, x, y), ())):
            off, color_off = distance(o, new[j])
            if off <= MAX_OFF and color_off <= max_color_off:
                yield off, i, j


def moved(old: list[Item], new: list[Item]):
    for i, o in enumerate(old):
        for j, n in enumerate(new):
            off, color_off = distance(o, n)
            if o.kind == n.kind and off <= MOVED and color_off <= MAX_COLOR_OFF:
                yield off, i, j


@dataclass
class Difference:
    count: int  # items in the old picture
    noun: str
    recolored: list[tuple] = field(default_factory=list)  # old, new, distance
    moved: list[tuple] = field(default_factory=list)
    gone: list[Item] = field(default_factory=list)
    extra: list[Item] = field(default_factory=list)

    @property
    def is_same(self) -> bool:
        return not (self.recolored or self.moved or self.gone or self.extra)

    def text(self) -> str:
        said = []
        if self.moved:
            said.append(f"{len(self.moved)} of {self.count} {self.noun}s moved, by {'up to ' if len(self.moved) > 1 else ''}"
                        f"{max(off for *_, off in self.moved):.3g} pixels")
        if self.gone:
            said.append(f"{len(self.gone)} of {self.count} {self.noun}s missing")
        if self.recolored:
            said.append(f"{len(self.recolored)} of {self.count} {self.noun}s in another colour")
        if self.extra:
            said.append(f"{len(self.extra)} extra {self.noun}{'s' if len(self.extra) > 1 else ''}")
        return ", ".join(said)


def find_difference(old: list[Item], new: list[Item], noun: str) -> Difference:
    _, old_left, new_left = match(old, new, in_place(old, new, MAX_COLOR_OFF))
    recolored, old_left, new_left = match(old_left, new_left, in_place(old_left, new_left, 255))
    moves, gone, extra = match(old_left, new_left, moved(old_left, new_left))
    return Difference(len(old), noun, recolored, moves, gone, extra)


@dataclass
class Comparison:
    size: str  # empty when both have the same
    lines: Difference
    marks: Difference
    lab: Difference

    @property
    def is_same(self) -> bool:
        return not self.size and self.lines.is_same and self.marks.is_same and self.lab.is_same

    def text(self) -> str:
        said = [part for part in (self.size, self.lines.text(), self.marks.text()) if part]
        if not self.lab.is_same:
            said.append(f"the lab's own grey lines changed{'' if said else ', not the mod' + chr(39) + 's'}: {self.lab.text()}")
        return ", ".join(said) or "the same"


def compare(old: Picture, new: Picture) -> Comparison:
    def of(picture: Picture, wanted) -> list[Item]:
        return [i for i in picture.items if wanted(i.kind)]

    is_mark = lambda kind: kind.startswith(TEXT)
    sizes = [f"{p.width} x {p.height}" for p in (old, new)]
    return Comparison(f"the picture was {sizes[0]} and is {sizes[1]}" if sizes[0] != sizes[1] else "",
                      find_difference(of(old, MOD.__eq__), of(new, MOD.__eq__), "line"),
                      find_difference(of(old, is_mark), of(new, is_mark), "mark"),
                      find_difference(of(old, LAB.__eq__), of(new, LAB.__eq__), "line"))


def thick(item: Item, color: tuple) -> list[Item]:
    is_steep = abs(item.b[1] - item.a[1]) > abs(item.b[0] - item.a[0])
    out = []
    for i in range(THICKNESS):
        x, y = (i - THICKNESS // 2, 0) if is_steep else (0, i - THICKNESS // 2)
        out.append(Item(item.kind, (item.a[0] + x, item.a[1] + y), (item.b[0] + x, item.b[1] + y), color, color))
    return out


def difference_picture(old: Picture, new: Picture) -> Picture:
    """What stayed in dark grey, then on top what is gone, new or in another colour."""
    found = compare(old, new)
    parts = (found.lines, found.marks, found.lab)
    gone = [o for part in parts for o in part.gone + [pair[0] for pair in part.moved]]
    extra = [n for part in parts for n in part.extra + [pair[1] for pair in part.moved]]
    recolored = [pair[1] for part in parts for pair in part.recolored]
    left = Counter(new.items) - Counter(extra) - Counter(recolored)
    items = [Item(i.kind, i.a, i.b, SAME, SAME) for i in left if i.kind != LAB]
    for changed, color in ((gone, GONE), (extra, NEW), (recolored, CHANGED_COLOR)):
        items += [copy for i in changed for copy in thick(i, color)]
    return Picture(max(old.width, new.width), max(old.height, new.height), "", items)
