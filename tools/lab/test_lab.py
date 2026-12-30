"""Tests of the lab itself: a suite that crashes, hangs, checks nothing or can't run must never count as a pass.

Run: python -I tools/lab/test_lab.py
"""
import contextlib
import io
import os
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import benchmark
import build
import lab
from suites import FAIL, PASS, SKIP, PassLines, Patterns, Result, Suite, Summary, run_suite
from test_coverage import Classify, FindFunctions, KnownProgram, ReadLines, Section  # run with these
from test_pictures import Comparing, Drawing, PictureSuite, PngFile, Projection
from test_scores import Lengths, Look, Presses, Times, Verdicts

GOOD = "print('PASS  a'); print('PASS  b'); print('ALL PASSED (0 failed)')"


class RunSuite(unittest.TestCase):
    def run_code(self, code, checks=2, timeout=20, judge=None):
        with tempfile.TemporaryDirectory() as folder:
            suite = Suite("fake", "none", [sys.executable, "-I", "-c", code], checks, judge or PassLines("PASSED (0 failed)"), timeout)
            return run_suite(suite, Path(folder), Path(folder))

    def test_good(self):
        result = self.run_code(GOOD)
        self.assertEqual((result.state, result.checks), (PASS, 2))

    def test_failed_check_with_exit_0(self):
        self.assertEqual(self.run_code("print('FAIL  a'); " + GOOD).state, FAIL)

    def test_exit_code(self):
        self.assertEqual(self.run_code(GOOD + "; raise SystemExit(1)").state, FAIL)

    def test_says_nothing(self):
        self.assertEqual(self.run_code("pass").state, FAIL)

    def test_stops_before_the_end(self):
        self.assertEqual(self.run_code("print('PASS  a'); print('PASS  b')").state, FAIL)

    def test_fewer_checks_than_known(self):
        result = self.run_code(GOOD, checks=3)
        self.assertEqual(result.state, FAIL)
        self.assertIn("2 checks", result.note)

    def test_crash(self):
        result = self.run_code("import os; os._exit(0xC0000005 - 2**32)")
        self.assertEqual(result.state, FAIL)
        self.assertIn("C0000005", result.note)

    def test_hang(self):
        result = self.run_code(GOOD + "; import time; time.sleep(60)", timeout=2)
        self.assertEqual(result.state, FAIL)
        self.assertIn("hung", result.note)

    def test_missing_program(self):
        suite = Suite("fake", "none", ["C:/no/such/program.exe"], 1, PassLines("x"))
        with tempfile.TemporaryDirectory() as folder:
            self.assertEqual(run_suite(suite, Path(folder), Path(folder)).state, FAIL)


class Judges(unittest.TestCase):
    def test_summary(self):
        self.assertEqual(Summary(r"(\d+) checks passed, (\d+) failed")("318 checks passed, 0 failed"), (318, 0, True))
        self.assertEqual(Summary(r"(\d+) checks passed, (\d+) failed")("300 checks passed, 18 failed"), (300, 18, True))
        self.assertEqual(Summary(r"(\d+) checks passed, (\d+) failed")("crash"), (0, 0, False))

    def report(self, missing=(), ambiguous=(), sha="AA", problems=0):
        return "\n".join([
            f"sha256: {sha}", "patterns found in SDK source: 267",
            f"mask/pattern length mismatch (parser or SDK issue): {problems}",
            "", "## Missing (0 matches)", *[f"- {n} (PATTERN_FUNCTION, a.cpp)" for n in missing],
            "", "## Ambiguous (>1 match)", *[f"- {n} (PATTERN_HOOK, a.cpp): {c} matches" for n, c in ambiguous],
            "", "## Parser problems",
        ])

    def test_patterns(self):
        judge = Patterns("AA", {"Old"}, {"Two": 2})
        self.assertEqual(judge(self.report(["Old"], [("Two", 2)])), (267, 0, True))
        self.assertEqual(judge(self.report(["Old", "New"], [("Two", 2)]))[1], 1)
        self.assertEqual(judge(self.report(["Old"], [("Two", 3)]))[1], 1)
        self.assertEqual(judge(self.report(["Old"], [("Two", 2), ("Other", 2)]))[1], 1)
        self.assertEqual(judge(self.report(problems=1))[1], 1)
        self.assertFalse(judge(self.report(sha="BB"))[2])
        self.assertFalse(judge("")[2])


class Verdict(unittest.TestCase):
    def results(self, *states):
        return [Result(f"s{i}", state, 1, "", 0) for i, state in enumerate(states)]

    def test_exit_codes(self):
        self.assertEqual(lab.verdict(self.results(PASS, PASS))[1], 0)
        self.assertEqual(lab.verdict(self.results(PASS, SKIP, FAIL))[1], 1)
        text, code = lab.verdict(self.results(PASS, SKIP))
        self.assertEqual(code, 2)
        self.assertNotIn("ALL", text)
        self.assertEqual(lab.verdict([])[1], 1)


class Compiler(unittest.TestCase):
    """The lab finds the compiler whatever the terminal it is started from has set."""

    def check(self, **leftover):
        with mock.patch.dict(os.environ, leftover):
            environment = build.compiler_environment()
        self.assertTrue(shutil.which("cl.exe", path=environment.get("Path", environment.get("PATH"))))
        return environment

    def long_path(self, length):
        return (os.environ["PATH"] + r";C:\some\folder" * length)[:length]

    def test_long_path(self):
        self.check(PATH=self.long_path(7500))

    def test_path_longer_than_a_command_line(self):
        self.check(PATH=self.long_path(8050))

    def test_leftover_visual_studio(self):
        self.check(VSINSTALLDIR="C:\\nothing\\")

    def test_leftover_compiler_options(self):
        self.assertFalse("CL" in self.check(CL="/Od"))  # assertNotIn would print every variable, keys and all

    def test_says_why(self):
        with tempfile.TemporaryDirectory() as folder:
            script = Path(folder) / "vcvars64.bat"
            script.write_text("@echo [ERROR:setup] it broke 1>&2\n@exit /b 3\n")
            with mock.patch("build.VCVARS", str(script)), self.assertRaisesRegex(build.Missing, r"exit 3.*it broke"):
                build.compiler_environment()

    def test_console_says_why_nothing_ran(self):
        said = io.StringIO()
        with tempfile.TemporaryDirectory() as folder, mock.patch("lab.OUT", Path(folder)), mock.patch("sys.argv", ["lab.py"]), \
                mock.patch("lab.copy_source", return_value="mod"), contextlib.redirect_stdout(said), \
                mock.patch("lab.compiler_environment", side_effect=build.Missing("the reason")):
            self.assertEqual(lab.main(), 2)
        self.assertEqual(said.getvalue().count("the reason"), 1)


class RecorderSource(unittest.TestCase):
    def test_no_recorder_is_a_skip(self):
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder) / "src"
            self.assertIn("none in", lab.copy_recorder(Path(folder), source / "Recorder"))
            builder = build.Builder(Path(folder), source, Path(folder) / "out", {})
            with self.assertRaisesRegex(build.Missing, "no recorder source"):
                builder.need("recorder")


class CommitSource(unittest.TestCase):
    def has_ray_caster(self, commit):
        with tempfile.TemporaryDirectory() as folder:
            (Path(folder) / "sdk/ZHMModSDK/Include").mkdir(parents=True)
            builder = benchmark.commit_builder(Path(folder) / "sdk", commit, Path(folder) / "base", {})
            self.assertTrue((builder.source / "AimAssist.cpp").exists())
            return (builder.source / "Recorder/RayCaster.cpp").exists()

    def test_brings_the_recorder(self):
        self.assertTrue(self.has_ray_caster("HEAD"))

    def test_commit_without_a_recorder(self):
        self.assertFalse(self.has_ray_caster(benchmark.BASE))


class Clips(unittest.TestCase):
    def test_no_clip_is_a_skip(self):
        suite = Suite("fake", "none", [sys.executable, "-c", GOOD], 2, PassLines("ALL PASSED"), clip=Path("C:/no/such/clip.hmrec"))
        with tempfile.TemporaryDirectory() as folder:
            result = lab.run_all([suite], mock.Mock(), Path(folder), "")[0]
        self.assertEqual((result.state, result.note), (SKIP, "no recording clip.hmrec"))


class Benchmark(unittest.TestCase):
    def compare(self, old, new, code=0, lines="4 lines, hash 1f"):
        """old and new: microseconds a frame of each build, or a function of the round."""
        count = {"old": 0, "new": 0}

        def run(command, folder, timeout):
            cost = {"old": old, "new": new}[folder.name]
            count[folder.name] += 1
            text = f"boxes: {lines if folder.name == 'new' else '4 lines, hash 1f'}\n" \
                   f"  game thread   median  {cost(count[folder.name]) if callable(cost) else cost:.1f}  p99 90.0\n"
            return (code if folder.name == "new" else 0), text

        with tempfile.TemporaryDirectory() as logs, mock.patch("benchmark.run_process", run):
            return benchmark.compare(Path("old"), Path("new"), ("old", "new"), Path(logs))

    def test_same(self):
        result, _ = self.compare(20, 20.4)
        self.assertEqual((result.state, result.note), (PASS, ""))

    def test_slower_warns(self):
        result, table = self.compare(20, 25)
        self.assertEqual(result.state, PASS)
        self.assertIn("slower: boxes, game thread 20.0 -> 25.0", result.note)
        self.assertIn("| slower |", table)

    def test_within_noise(self):
        # The old build runs twice a round: its first and second runs differ by 4.
        result, _ = self.compare(lambda run: 20 + 4 * (run % 2), 25)
        self.assertEqual(result.note, "")

    def test_crash_fails(self):
        self.assertEqual(self.compare(20, 20, code=3)[0].state, FAIL)

    def test_prints_nothing_fails(self):
        self.assertEqual(self.compare(20, 20, lines="garbage")[0].state, FAIL)

    def test_other_lines(self):
        self.assertIn("draws other lines: boxes", self.compare(20, 20, lines="5 lines, hash 2a")[0].note)


if __name__ == "__main__":
    unittest.main()
