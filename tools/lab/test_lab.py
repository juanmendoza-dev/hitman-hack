"""Tests of the lab itself: a suite that crashes, hangs, checks nothing or can't run must never count as a pass.

Run: python -I tools/lab/test_lab.py
"""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import lab
from suites import FAIL, PASS, SKIP, PassLines, Patterns, Result, Suite, Summary, run_suite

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


if __name__ == "__main__":
    unittest.main()
