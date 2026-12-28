"""Tests of the pictures: what goes from the mod's world lines to the screen, and which changes the comparison sees.

Run: python -I tools/lab/test_lab.py (these are part of it)
"""
import contextlib
import io
import random
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import pictures
from picture import LAB, MOD, Item, NotAPicture, Picture, draw, png_bytes, read_png, read_shot, take
from picture_compare import CHANGED_COLOR, GONE, compare, difference_picture

RED, WHITE = (255, 0, 0, 255), (255, 255, 255, 255)
# A camera in the origin that looks along +x, with +z up: x right is -y. Near plane at 0.1, scales 1, 200 x 100.
CAMERA = "camera 0 0 0 1 -1 0 0 0 0 1 0 0 0 0 0.1 0"


def item(ax, ay, bx, by, color=RED, kind=MOD):
    return Item(kind, (ax, ay), (bx, by), color, color)


def shot(*lines):
    return read_shot("\n".join(["shot 200 100", "what a test", CAMERA, *lines, "end"]))


def line(a, b, color=(1, 0, 0, 1), kind="line"):
    return " ".join(map(str, (kind, *a, *color, *b, *color)))


class Projection(unittest.TestCase):
    def test_straight_ahead_is_the_middle(self):
        only = take(shot(line((10, 0, 0), (10, -5, 0)))).items[0]
        self.assertEqual((only.a, only.b), ((100, 50), (150, 50)))

    def test_up_is_up(self):
        self.assertEqual(take(shot(line((10, 0, 0), (10, 0, 5)))).items[0].b, (100, 25))

    def test_behind_the_camera_is_gone(self):
        self.assertEqual(take(shot(line((-10, 0, 0), (-1, 2, 0)))).items, [])

    def test_through_the_near_plane(self):
        # From ahead to behind, 1 cm to the right: cut at 0.1 m, not mirrored to the other side.
        only = take(shot(line((10, 0, 0), (-10, -0.02, 0)))).items[0]
        self.assertAlmostEqual(only.b[0], 100 * (1 + 0.0099 / 0.1), 1)
        self.assertGreater(only.b[0], 100)

    def test_cut_at_the_edge_of_the_screen(self):
        only = take(shot(line((10, 0, 0), (10, -40, 0)))).items[0]
        self.assertEqual((only.a, only.b), ((100, 50), (200, 50)))

    def test_color_at_the_cut(self):
        only = take(shot("line 10 0 0 0 0 0 1 10 -20 0 1 1 1 1")).items[0]
        self.assertEqual(only.color_b, (128, 128, 128, 255))

    def test_text_keeps_its_place(self):
        only = take(shot("text 40 30 0 1 1 1 x")).items[0]
        self.assertEqual((only.kind, only.a, only.color_a), ("text x", (40, 30), (0, 255, 255, 255)))

    def test_a_shot_that_was_cut_off(self):
        with self.assertRaises(NotAPicture):
            read_shot("shot 200 100\nwhat a test\n" + CAMERA + "\n")


class Drawing(unittest.TestCase):
    def pixels(self, *items, width=8, height=4):
        data = draw(Picture(width, height, "", list(items)))
        return {(i % width, i // width): tuple(data[3 * i:3 * i + 3]) for i in range(width * height) if any(data[3 * i:3 * i + 3])}

    def test_a_flat_line(self):
        self.assertEqual(self.pixels(item(1, 2.5, 5, 2.5)), {(x, 2): (255, 0, 0) for x in (1, 2, 3, 4)})

    def test_a_steep_line(self):
        self.assertEqual(self.pixels(item(3.5, 0, 3.5, 4)), {(3, y): (255, 0, 0) for y in range(4)})

    def test_the_direction_does_not_matter(self):
        self.assertEqual(self.pixels(item(0.3, 0.2, 7.1, 3.4)), self.pixels(item(7.1, 3.4, 0.3, 0.2)))

    def test_the_last_one_is_on_top(self):
        self.assertEqual(self.pixels(item(0, 1.5, 8, 1.5), item(2.5, 0, 2.5, 4, WHITE))[2, 1], (255, 255, 255))

    def test_half_transparent(self):
        self.assertEqual(self.pixels(item(0, 1.5, 2, 1.5, (200, 100, 0, 128)))[0, 1], (100, 50, 0))

    def test_on_the_very_edge(self):
        self.pixels(item(0, 4, 8, 4), item(8, 0, 8, 4))  # half a pixel outside: must not wrap to the next row


class PngFile(unittest.TestCase):
    PICTURE = Picture(20, 10, "a line and a mark", [item(1.25, 2, 15, 8), item(2, 2, 9, 9, (80, 80, 80, 255), LAB),
                                                    Item("text x", (10, 5), (10, 5), WHITE, WHITE)])

    def test_there_and_back(self):
        picture, pixels = read_png(png_bytes(self.PICTURE))
        self.assertEqual(picture, self.PICTURE)
        self.assertEqual(pixels, draw(self.PICTURE))

    def test_the_same_twice(self):
        self.assertEqual(png_bytes(self.PICTURE), png_bytes(self.PICTURE))

    def test_somebody_elses_png(self):
        with self.assertRaises(NotAPicture):
            read_png(png_bytes(self.PICTURE).replace(b"zTXt", b"zzzt"))
        with self.assertRaises(NotAPicture):
            read_png(b"not a png")


class Comparing(unittest.TestCase):
    """What must not matter, and what must."""

    def setUp(self):
        roll = random.Random(7)
        self.lines = [item(roll.uniform(0, 1920), roll.uniform(0, 1080), roll.uniform(0, 1920), roll.uniform(0, 1080), roll.choice((RED, WHITE)))
                      for _ in range(300)]
        # A skeleton line 4 pixels thick: four lines, one pixel apart.
        self.lines += [item(500 + i, 300, 500 + i, 400, WHITE) for i in range(4)]
        self.roll = roll

    def compare(self, new):
        return compare(Picture(1920, 1080, "", self.lines), Picture(1920, 1080, "", new))

    def changed(self, number, **fields):
        import dataclasses
        return [*self.lines[:number], dataclasses.replace(self.lines[number], **fields), *self.lines[number + 1:]]

    def test_the_same(self):
        self.assertTrue(self.compare(list(self.lines)).is_same)

    def test_another_order(self):
        self.roll.shuffle(new := list(self.lines))
        self.assertTrue(self.compare(new).is_same)

    def test_drawn_from_the_other_end(self):
        self.assertTrue(self.compare([Item(i.kind, i.b, i.a, i.color_b, i.color_a) for i in self.lines]).is_same)

    def test_rounding(self):
        def near(point):
            return tuple(value + self.roll.uniform(-0.2, 0.2) for value in point)
        new = [Item(i.kind, near(i.a), near(i.b), (*i.color_a[:3], 254), i.color_b) for i in self.lines]
        self.assertTrue(self.compare(new).is_same)

    def test_moved_by_two_pixels(self):
        old = self.lines[5]
        found = self.compare(self.changed(5, a=(old.a[0] + 2, old.a[1]), b=(old.b[0] + 2, old.b[1])))
        self.assertFalse(found.is_same)
        self.assertEqual(found.text(), "1 of 304 lines moved, by 2 pixels")

    def test_one_end_moved_by_two_pixels(self):
        old = self.lines[5]
        self.assertFalse(self.compare(self.changed(5, b=(old.b[0], old.b[1] - 2))).is_same)

    def test_a_missing_line(self):
        self.assertEqual(self.compare(self.lines[:9] + self.lines[10:]).text(), "1 of 304 lines missing")

    def test_a_missing_line_under_the_same_line(self):
        self.lines.append(self.lines[0])
        self.assertFalse(self.compare(self.lines[:-1]).is_same)

    def test_one_of_four_copies_missing(self):
        self.assertFalse(self.compare(self.lines[:-1]).is_same)

    def test_an_extra_line(self):
        self.assertEqual(self.compare([*self.lines, item(3, 3, 900, 900)]).text(), "1 extra line")

    def test_a_wrong_color(self):
        found = self.compare(self.changed(3, color_a=(0, 255, 0, 255), color_b=(0, 255, 0, 255)))
        self.assertEqual(found.text(), "1 of 304 lines in another colour")

    def test_a_slightly_wrong_color(self):
        old = self.lines[3]
        dimmer = tuple(max(value - 5, 0) for value in old.color_a[:3]) + (255,)
        self.assertFalse(self.compare(self.changed(3, color_a=dimmer, color_b=dimmer)).is_same)

    def test_a_mark_moved(self):
        old = Picture(100, 100, "", [Item("text x", (10, 5), (10, 5), WHITE, WHITE)])
        new = Picture(100, 100, "", [Item("text x", (13, 5), (13, 5), WHITE, WHITE)])
        self.assertEqual(compare(old, new).text(), "1 of 1 marks moved, by 3 pixels")

    def test_another_letter(self):
        old = Picture(100, 100, "", [Item("text x", (10, 5), (10, 5), WHITE, WHITE)])
        new = Picture(100, 100, "", [Item("text o", (10, 5), (10, 5), WHITE, WHITE)])
        self.assertFalse(compare(old, new).is_same)

    def test_the_labs_own_lines_are_named_as_such(self):
        old = Picture(100, 100, "", [item(1, 1, 50, 50), item(1, 1, 50, 50, kind=LAB)])
        self.assertEqual(compare(old, Picture(100, 100, "", old.items[:1])).text(), "the lab's own grey lines changed, not the mod's: 1 of 1 lines missing")

    def test_another_size(self):
        self.assertFalse(compare(Picture(100, 100, "", []), Picture(200, 100, "", [])).is_same)

    def test_the_difference_shows_what_changed(self):
        new = self.lines[1:]
        shown = difference_picture(Picture(1920, 1080, "", self.lines), Picture(1920, 1080, "", new))
        self.assertTrue(any(i.color_a == GONE for i in shown.items))
        self.assertFalse(any(i.color_a == CHANGED_COLOR for i in shown.items))


SCENES = {"one": [item(1, 1, 50, 50)], "two": [item(5, 1, 5, 90, WHITE)]}


class PictureSuite(unittest.TestCase):
    """The suite and the accept command, with a made-up program in place of the mod."""

    def setUp(self):
        self.folder = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.saved, self.out = self.folder / "saved", self.folder / "out"
        self.saved.mkdir()
        self.scenes = {name: list(items) for name, items in SCENES.items()}
        self.enterContext(mock.patch("pictures.SAVED", self.saved))
        self.enterContext(mock.patch("pictures.draw_scenes", lambda program: {
            name: Picture(100, 100, f"scene {name}", items) for name, items in self.scenes.items()}))

    def run_suite(self):
        said = io.StringIO()
        with contextlib.redirect_stdout(said):
            code = pictures.run_suite(Path("bench.exe"), self.out)
        return code, said.getvalue()

    def accept(self, *names):
        with contextlib.redirect_stdout(io.StringIO()):
            pictures.accept(pictures.draw_scenes(None), list(names))

    def test_accepted_then_the_same(self):
        self.accept()
        code, said = self.run_suite()
        self.assertEqual(code, 0, said)
        self.assertIn("ALL PASSED", said)

    def test_a_change_is_named_and_drawn(self):
        self.accept()
        self.scenes["two"] = [item(9, 1, 9, 90, WHITE)]
        code, said = self.run_suite()
        self.assertEqual(code, 1)
        self.assertRegex(said, r"FAIL  two: 1 of 1 lines moved, by 4 pixels")
        self.assertIn("PASS  one", said)
        self.assertTrue((self.out / "two-old-new-difference.png").exists())

    def test_the_suite_never_saves(self):
        code, said = self.run_suite()
        self.assertEqual(code, 1)
        self.assertIn("FAIL  one: not saved yet", said)
        self.assertEqual(list(self.saved.iterdir()), [])

    def test_a_saved_picture_without_a_scene(self):
        self.accept()
        del self.scenes["two"]
        self.assertRegex(self.run_suite()[1], "FAIL  two: saved, but there is no such scene")

    def test_accept_drops_a_picture_without_a_scene(self):
        self.accept()
        del self.scenes["two"]
        self.accept()
        self.assertEqual([path.stem for path in self.saved.iterdir()], ["one"])

    def test_accept_one(self):
        self.accept()
        self.scenes = {name: [item(9, 9, 80, 9)] for name in self.scenes}
        self.accept("one")
        self.assertRegex(self.run_suite()[1], r"PASS  one[\s\S]*FAIL  two")

    def test_accept_leaves_the_same_pictures_alone(self):
        self.accept()
        before = (self.saved / "one.png").stat().st_mtime_ns
        self.scenes["two"] = []
        self.accept()
        self.assertEqual((self.saved / "one.png").stat().st_mtime_ns, before)

    def test_a_saved_picture_that_was_painted_over(self):
        self.accept()
        one, two = (png_bytes(Picture(100, 100, f"scene {name}", items)) for name, items in SCENES.items())
        pixels = lambda data: data[data.index(b"IDAT"):]
        (self.saved / "one.png").write_bytes(one[:one.index(b"IDAT") - 4] + two[two.index(b"IDAT") - 4:])
        self.assertNotEqual(pixels(one), pixels(two))
        self.assertRegex(self.run_suite()[1], "FAIL  one: the saved picture doesn't show its own lines")


if __name__ == "__main__":
    unittest.main()
