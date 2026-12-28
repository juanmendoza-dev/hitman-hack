"""Compares the scores of two builds press by press, and says better, worse, the same or mixed.

A press counts as changed from Measure.counts_from on. Those limits were measured on 2026-12-27: the same build was scored with the
button pressed 1 or 2 frames later and with its gain 1% off, changes that mean nothing. 99 of 100 values moved by less than the
limit, 95 of 100 with the mouse shown 2 frames later. No more than 1 press began or ceased to fail, 7 with 2 frames.
A measure counts when more than MIN_SHARE of the presses changed, a failure from MIN_PRESSES on, and one direction has to outnumber the
other CLEARLY to 1. So a single outlier never decides, but it is always listed. Where measures disagree, each press is weighed first:
its largest change for the better against its largest for the worse, in limits. Then the presses are counted by the same rule.
"""
import math
from collections import Counter
from dataclasses import dataclass, field
from statistics import median_low

from aim_score import NEVER, Score

MIN_PRESSES = 3
MIN_SHARE = 1 / 15
CLEARLY = 3
MOST_OTHER_TARGETS = 0.1  # share of the presses. They are left out of most measures, above this too many are
BETTER, WORSE, SAME, MIXED = "better", "worse", "the same", "mixed"


def balance(better: float, worse: float) -> str:
    if better == worse:
        return MIXED if better else SAME
    if min(better, worse) * CLEARLY > max(better, worse):
        return MIXED
    return BETTER if better > worse else WORSE


@dataclass(frozen=True)
class Measure:
    field: str  # of Score
    name: str
    unit: str = ""  # "" for the things that shouldn't happen: they are counted
    scale: float = 1.0  # from the score's unit to this one
    counts_from: float = 0.0  # in the score's unit
    more_is_better: bool = False

    @property
    def is_failure(self) -> bool:
        return not self.unit

    def text(self, value: float | None) -> str:
        if value is None:
            return "-"
        return "never" if value == NEVER else f"{value * self.scale:.{2 if self.unit == 's' else 1 if self.unit == 'cm' else 0}f} {self.unit}"


MEASURES = [
    Measure("first_on", "First on the head after", "s", counts_from=0.025),
    Measure("stays_on", "Stays on it after", "s", counts_from=0.025),
    Measure("overshoot", "Overshoot past the middle", "cm", 100, 0.03),
    Measure("share_of_lock", "On the head while locked", "%", 100, 0.03, more_is_better=True),
    Measure("share_of_press", "On the head while pressed", "%", 100, 0.03, more_is_better=True),
    Measure("settled_miss", "Off the middle once settled", "cm", 100, 0.01),
    Measure("never_there", "Never got there"),
    Measure("stopped", "Stopped by itself"),
    Measure("dropped_gain", "Threw its gain away"),
]
NEXT_HEAD = Measure("next_head", "Next head after a kill", "s", counts_from=0.025)


@dataclass
class Pair:
    """One press, scored in both builds."""
    clip: str
    where: str  # for people: when, and which frame
    base: Score
    new: Score

    @property
    def is_same_target(self) -> bool:
        return None in (self.base.first_target, self.new.first_target) or self.base.first_target == self.new.first_target


@dataclass
class Change:
    pair: Pair
    measure: Measure
    size: float  # over 0: better. Infinite: from or to never

    @property
    def limits(self) -> float:
        """How many times the limit it is. A failure outweighs everything."""
        return math.inf if self.measure.is_failure else abs(self.size) / self.measure.counts_from


@dataclass
class Row:
    """One measure over all presses that can be compared in it."""
    measure: Measure
    base: list[float]
    new: list[float]
    only_base: int = 0  # presses in which only that build has a number. A build that gives up early has fewer
    only_new: int = 0
    changes: list[Change] = field(default_factory=list)  # only those over the limit

    def count(self, verdict: str) -> int:
        return sum((change.size > 0) == (verdict == BETTER) for change in self.changes)

    @property
    def verdict(self) -> str:
        better, worse = self.count(BETTER), self.count(WORSE)
        share = 0 if self.measure.is_failure else MIN_SHARE
        is_enough = max(better, worse) >= MIN_PRESSES and max(better, worse) > share * max(len(self.base), len(self.new))
        return balance(better, worse) if is_enough else SAME

    def typical(self, values: list[float]) -> str:
        if self.measure.is_failure:
            return f"{sum(values):.0f} of {len(values)}"
        return self.measure.text(median_low(values) if values else None)

    def worst_tenth(self, values: list[float]) -> str:
        """1 press in 10 is as bad as this or worse."""
        ranked = sorted(values, reverse=not self.measure.more_is_better)
        return self.measure.text(ranked[len(ranked) // 10]) if ranked else "-"


def gain(measure: Measure, base: float, new: float) -> float:
    """How much better new is, in the score's unit. 0 when it is too little to count."""
    if base == new:
        return 0.0
    size = new - base if measure.more_is_better else base - new
    return size if abs(size) > measure.counts_from or measure.is_failure else 0.0


def compare(measure: Measure, pairs: list[Pair]) -> Row:
    """Failures count for every press. The rest only where both builds went for the same NPC: another one is another task."""
    row = Row(measure, [], [])
    for pair in pairs:
        base, new = getattr(pair.base, measure.field), getattr(pair.new, measure.field)
        if not (measure.is_failure or pair.is_same_target):
            continue
        row.only_base += new is None and base is not None
        row.only_new += base is None and new is not None
        if None in (base, new):
            continue
        row.base.append(base)
        row.new.append(new)
        if size := gain(measure, base, new):
            row.changes.append(Change(pair, measure, size))
    return row


@dataclass
class Table:
    """All measures of one way to start: with the gain known, with none, or with a staged kill."""
    title: str
    pairs: list[Pair]
    measures: list[Measure]

    def __post_init__(self):
        self.rows = [compare(measure, self.pairs) for measure in self.measures]

    @property
    def other_targets(self) -> list[Pair]:
        return [pair for pair in self.pairs if not pair.is_same_target]

    @property
    def verdict(self) -> str:
        telling = [row for row in self.rows if row.verdict != SAME]
        found = {row.verdict for row in telling}
        if len(found) < 2:
            return found.pop() if found else SAME
        presses = Counter(weigh([change for row in telling for change in row.changes if change.pair is pair]) for pair in self.pairs)
        return balance(presses[BETTER] + presses[MIXED], presses[WORSE] + presses[MIXED])


def weigh(changes: list[Change]) -> str:
    """All changes of one press."""
    return balance(max((change.limits for change in changes if change.size > 0), default=0),
                   max((change.limits for change in changes if change.size < 0), default=0))


def verdict(tables: list[Table]) -> str:
    """Better only when nothing speaks against it: it decides what gets installed."""
    found = {table.verdict for table in tables} - {SAME}
    if any(len(table.other_targets) > MOST_OTHER_TARGETS * len(table.pairs) for table in tables):
        found.add(MIXED)  # they go for other people, and no score here says whose choice was right
    if not found:
        return SAME
    if found == {BETTER}:
        return MIXED if any(row.measure.is_failure and row.count(WORSE) > row.count(BETTER) for table in tables for row in table.rows) else BETTER
    return WORSE if WORSE in found and BETTER not in found else MIXED


def against(tables: list[Table], verdict: str) -> list[tuple[Table, Row]]:
    """The measures that don't say what the verdict says."""
    return [(table, row) for table in tables for row in table.rows if verdict in (BETTER, WORSE) and row.verdict not in (SAME, verdict)]


def is_identical(tables: list[Table]) -> bool:
    return all(pair.base == pair.new for table in tables for pair in table.pairs)


def biggest(tables: list[Table], most: int) -> list[Change]:
    """The largest change of each press that changed, failures and nevers first, then by how many limits it is over."""
    per_press: dict[tuple[str, str], Change] = {}
    for change in (change for table in tables for row in table.rows for change in row.changes):
        press = change.pair.clip, change.pair.where
        if press not in per_press or change.limits > per_press[press].limits:
            per_press[press] = change
    return sorted(per_press.values(), key=lambda change: change.limits, reverse=True)[:most]
