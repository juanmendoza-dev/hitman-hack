"""Tests of the aim scores, on made-up presses whose right answer is known. Run by test_lab.py."""
import math
import unittest

import score_compare as compare
from aim_presses import MIN_DISTANCE, Rounds, nearest_in_reach
from aim_score import HEAD_RADIUS, NEVER, SETTLED, STAY, AimStep, Sample, Score, first_stay, look, next_head, overshoot, settled, staying
from score_compare import BETTER, MEASURES, MIXED, SAME, WORSE, Pair, Table
from scores import notes

FRAME = 0.01


def track(*misses, target=1, start=0.0, dead=False, dies=False):
    """One sample a frame. A miss under 0 is on the other side of the head."""
    out = [Sample(start + i * FRAME, FRAME, target, True, dead, False, abs(miss), (miss, 0.0)) for i, miss in enumerate(misses)]
    if dies:
        out[-1].dies_next, out[-1].next_since = True, start + len(misses) * FRAME
    return out


class Look(unittest.TestCase):
    def step(self, forward):
        return AimStep(1, 1, 3, 1, (0, 0, 0), forward, (0, 0, 0))

    def test_a_head_radius_at_two_distances(self):
        for distance in (10, 50):
            miss, offset = look((HEAD_RADIUS, distance, 0), self.step((0, 1, 0)))
            self.assertAlmostEqual(miss, HEAD_RADIUS, 5)
            self.assertAlmostEqual(offset[0], HEAD_RADIUS, 5)  # looking along y, x is to the right

    def test_up(self):
        miss, offset = look((0, 10, 0.5), self.step((0, 1, 0)))
        self.assertAlmostEqual(offset[1], miss, 5)

    def test_behind_is_never_near(self):
        self.assertAlmostEqual(look((0, -10, 0), self.step((0, 1, 0)))[0], 10)


class Times(unittest.TestCase):
    def test_passing_over_the_head_is_not_staying(self):
        samples = track(1, 0.05, -0.05, -0.5, *[0.05] * 40)
        self.assertEqual(first_stay(samples)[0], 4)

    def test_never_stays(self):
        self.assertIsNone(first_stay(track(*[0.05] * int(STAY / FRAME))))  # one frame short

    def test_another_target_starts_again(self):
        samples = track(*[0.05] * 15) + track(*[0.05] * 30, target=2, start=0.15)
        self.assertEqual(first_stay(samples)[0], 15)

    def test_a_missing_head_does_not_break_it(self):
        samples = track(*[0.05] * 30)
        samples[5].miss = None
        self.assertIsNotNone(staying(samples, 0))

    def test_next_head(self):
        samples = track(0.01, 0.01, dies=True) + track(0.01, 0.01, 0.01, dead=True, start=0.02) + track(1, 0.5, 0.05, target=2, start=0.05)
        self.assertAlmostEqual(next_head(samples), 0.05)  # dead from 0.02 on, on the next head at 0.07

    def test_no_next_head(self):
        samples = track(0.01, dies=True) + track(0.01, 0.01, dead=True, start=0.01)
        self.assertEqual(next_head(samples), NEVER)
        self.assertIsNone(next_head(track(0.01, 0.01)))
        samples[0].next_since = None  # nobody else was near
        self.assertIsNone(next_head(samples))


class Lengths(unittest.TestCase):
    def test_overshoot(self):
        self.assertAlmostEqual(overshoot(track(1, 0.5, -0.3, -0.1, 0.0), 4), 0.3)
        self.assertEqual(overshoot(track(1, 0.5, 0.1, 0.0), 3), 0)

    def test_no_overshoot_when_it_starts_on_the_head(self):
        self.assertIsNone(overshoot(track(0.05, -0.05), 1))

    def test_settled_leaves_out_the_way_there(self):
        samples = track(*[2.0] * int(SETTLED / FRAME), *[0.03] * 20)
        self.assertAlmostEqual(settled(samples), 0.03)

    def test_settled_counts_time_not_frames(self):
        samples = track(*[2.0] * 21, 0.01, 0.01, 0.01, 0.04)
        samples[-1].lasts = 1.0
        self.assertAlmostEqual(settled(samples), 0.04)


def pairs(*values, field="first_on", others=0):
    """(before, after) of one measure, everything else the same."""
    return [Pair("clip", str(i), Score(1, **{field: a}), Score(2 if i < others else 1, **{field: b})) for i, (a, b) in enumerate(values)]


def judge(*tables):
    return compare.verdict([Table("", table, MEASURES) for table in tables])


class Verdicts(unittest.TestCase):
    same, slower, faster = [(0.1, 0.1)], [(0.1, 0.2)], [(0.2, 0.1)]

    def test_same(self):
        self.assertEqual(judge(pairs(*self.same * 20)), SAME)

    def test_worse_and_better(self):
        self.assertEqual(judge(pairs(*self.slower * 5 + self.same * 15)), WORSE)
        self.assertEqual(judge(pairs(*self.faster * 5 + self.same * 15)), BETTER)

    def test_too_small_to_count(self):
        self.assertEqual(judge(pairs(*[(0.1, 0.12)] * 20)), SAME)

    def test_one_outlier_does_not_decide_but_is_listed(self):
        table = Table("", pairs((0.1, NEVER), *self.same * 19), MEASURES)
        self.assertEqual(compare.verdict([table]), SAME)
        self.assertEqual([change.pair.where for change in compare.biggest([table], 5)], ["0"])

    def test_an_outlier_does_not_hide_the_rest(self):
        self.assertEqual(judge(pairs((5.0, 0.1), *self.slower * 10)), WORSE)  # the average got better

    def test_few_of_many_are_not_enough(self):
        self.assertEqual(judge(pairs(*self.slower * 5 + self.same * 95)), SAME)

    def test_both_ways_is_mixed(self):
        self.assertEqual(judge(pairs(*self.slower * 5, *self.faster * 5)), MIXED)

    def test_faster_but_overshoots(self):
        table = pairs(*self.faster * 10)
        for pair in table:
            pair.base.overshoot, pair.new.overshoot = 0.0, 0.2
        self.assertEqual(judge(table), MIXED)

    def test_new_failures_block_better(self):
        table = pairs(*self.faster * 20)
        self.assertEqual(judge(table), BETTER)
        table[0].new.stopped = True
        self.assertEqual(judge(table), MIXED)

    def test_three_new_failures_are_worse(self):
        self.assertEqual(judge(pairs(*[(False, True)] * 3, *[(False, False)] * 97, field="dropped_gain")), WORSE)

    def test_better_in_one_way_worse_in_another(self):
        self.assertEqual(judge(pairs(*self.faster * 20), pairs(*self.slower * 20)), MIXED)

    def test_never_arriving_loses(self):
        self.assertEqual(judge(pairs(*[(0.1, NEVER)] * 5)), WORSE)
        self.assertEqual(judge(pairs(*[(NEVER, 0.1)] * 5)), BETTER)

    def test_a_number_in_one_build_only_is_no_change_but_is_told(self):
        table = Table("", pairs(*[(0.1, None)] * 5, (0.3, 0.3)), MEASURES)
        self.assertEqual(compare.verdict([table]), SAME)
        row = table.rows[0]
        self.assertEqual((row.only_base, row.only_new, row.base, row.new), (5, 0, [0.3], [0.3]))
        self.assertIn("first on the head after 5:0", "\n".join(notes([table])))

    def test_other_targets(self):
        self.assertEqual(judge(pairs(*self.same * 20, others=2)), SAME)
        self.assertEqual(judge(pairs(*self.same * 20, others=3)), MIXED)
        self.assertEqual(judge(pairs(*self.faster * 20, others=20)), MIXED)  # not compared: another NPC is another task

    def test_failures_count_with_another_target_too(self):
        table = Table("", pairs(*[(False, True)] * 5, field="stopped", others=5), MEASURES)
        self.assertEqual({row.measure.field: row.verdict for row in table.rows}["stopped"], WORSE)

    def test_identical(self):
        table = Table("", pairs(*self.same), MEASURES)
        self.assertTrue(compare.is_identical([table]))
        table.pairs[0].new.words = "stopped"
        self.assertFalse(compare.is_identical([table]))


class Presses(unittest.TestCase):
    def test_rounds(self):
        rounds = Rounds(2.5, 0.8, 1.7)
        self.assertEqual([rounds.number(t) for t in (0.5, 0.9, 2.4, 2.6, 3.4)], [None, 0, 0, None, 1])

    def test_nearest_in_reach(self):
        class Fake:
            def __init__(self, **values):
                self.__dict__.update(values)
        def npc(number, x, y, alive=True):
            return Fake(id=number, position=(x, y, 0.0), head=(x, y, 1.6), alive=alive)
        def who(*npcs):  # the camera 4 m behind 47, looking along y
            return nearest_in_reach(Fake(camera=(1, 0, 0, 0, 0, 1, 0, -1, 0, 0, -4, 1.66), player=(1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0), npcs=npcs))
        self.assertEqual(who(npc(1, 2, 20), npc(2, 1, 20)), 2)
        self.assertEqual(who(npc(1, 2, 20), npc(2, 1, 20, alive=False)), 1)
        self.assertIsNone(who(npc(1, 0, MIN_DISTANCE - 0.1), npc(2, 0, 51), npc(3, 20, 20)))
        self.assertEqual(who(npc(1, 20, 20)), None)
        frame = Fake(camera=(1, 0, 0, 0, 0, 1, 0, -1, 0, 0, -4, 1.66), player=(1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0), npcs=[npc(1, 20, 20), npc(2, 22, 20)])
        self.assertEqual(nearest_in_reach(frame, around=(20, 20, 1.66), without=1), 2)
        self.assertIsNone(who(npc(1, 1, -1.8)))  # beside the line from the camera to 47: turning to him would swing the camera away


if __name__ == "__main__":
    unittest.main()
