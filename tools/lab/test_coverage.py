"""Tests of the coverage report: a line must never be called run when it wasn't, and missing data must never pass for a measurement.

Run: python -I tools/lab/test_coverage.py (test_lab.py runs these too)
"""
import re
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build
import coverage
from coverage_report import DLL, DLL_PARTLY, NEVER, TEST, TEST_PARTLY, Source, State, classify, find_functions, mod_section, ranges, read_lines
from suites import PASS, PassLines, Suite

KNOWN = Path(__file__).resolve().parent / "known"
WORDS = {"run": State.YES, "partly": State.PARTLY, "never": State.NO}
SOURCE = Path("C:/lab/src")


def xml(*functions: str, module: str = "test.exe") -> str:
    files = '<source_file id="0" path="C:\\lab\\src\\a.cpp" /><source_file id="1" path="C:\\sdk\\b.h" />'
    return (f'<results><modules><module name="{module}"><functions>{"".join(functions)}</functions>'
            f"<source_files>{files}</source_files></module></modules></results>")


def function(name: str, lines: dict[int, str], file: int = 0) -> str:
    each = "".join(f'<range source_id="{file}" start_line="{n}" end_line="{n}" covered="{c}" />' for n, c in lines.items())
    return f'<function name="{name.replace("<", "&lt;")}"><ranges>{each}</ranges></function>'


class ReadLines(unittest.TestCase):
    def read(self, text: str, module: str = "test.exe") -> dict:
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "a.xml"
            path.write_text(text, encoding="utf-8")
            return read_lines(path, module, SOURCE)

    def test_only_the_mods_own_files(self):
        self.assertEqual(self.read(xml(function("A", {1: "yes"}), function("B", {1: "yes"}, file=1))), {("a.cpp", 1): State.YES})

    def test_a_lambda_that_never_ran_makes_its_line_partly(self):
        found = self.read(xml(function("Outer", {1: "yes", 2: "yes"}), function("operator()", {2: "no"})))
        self.assertEqual(found, {("a.cpp", 1): State.YES, ("a.cpp", 2): State.PARTLY})

    def test_two_versions_of_a_template_are_one_function(self):
        found = self.read(xml(function("Twice<int>", {1: "yes", 2: "no"}), function("Twice<float>", {1: "yes", 2: "yes"})))
        self.assertEqual(found, {("a.cpp", 1): State.YES, ("a.cpp", 2): State.YES})

    def test_other_module_is_no_data(self):
        self.assertEqual(self.read(xml(function("A", {1: "yes"}), module="zhmmodsdk.dll")), {})


class Classify(unittest.TestCase):
    def test_the_dll_and_the_test_programs_stay_apart(self):
        dll = {("a", 1): State.YES, ("a", 2): State.PARTLY, ("a", 3): State.NO, ("a", 4): State.NO, ("a", 5): State.NO}
        tests = {("a", 1): State.NO, ("a", 2): State.YES, ("a", 3): State.YES, ("a", 4): State.PARTLY, ("a", 6): State.NO}
        self.assertEqual(classify(dll, tests), {("a", 1): DLL, ("a", 2): DLL_PARTLY, ("a", 3): TEST, ("a", 4): TEST_PARTLY,
                                                ("a", 5): NEVER, ("a", 6): NEVER})

    def test_ranges_stop_at_a_line_of_another_kind(self):
        self.assertEqual(ranges([3, 4, 8, 20], [1, 3, 4, 8, 12, 20]), [(3, 8), (20, 20)])


class FindFunctions(unittest.TestCase):
    def names(self, text: str) -> list:
        return [(f.name, f.first, f.last) for f in find_functions(text)]

    def test_plain_and_nested(self):
        self.assertEqual(self.names("namespace A {\n  int F(int a = 3) {\n    if (a) { return 1; }\n    return 2;\n  }\n}\n"), [("F", 2, 5)])

    def test_methods_and_constructors(self):
        text = "struct S {\n  S(int a) : m_A { a }, m_B(2) {\n  }\n  bool Has() const noexcept { return true; }\n  int m_C { 3 };\n};\n" \
               "auto S::Get() const -> int\n{\n  return 1;\n}\n"
        self.assertEqual(self.names(text), [("S", 2, 3), ("Has", 4, 4), ("S::Get", 7, 10)])

    def test_not_functions(self):
        self.assertEqual(self.names('// void F() {\nconst char* c = "int G() {";\nint t[] = { Max(1, 2) };\nenum class E { A };\n#define X(a) f(a) {\n'
                                    "int Declared(int a);\n/* int H() {\n} */\n"), [])

    def test_aligned_struct_is_not_a_function(self):
        self.assertEqual(self.names("struct alignas(16) Hit {\n  int m_A;\n};\ntemplate <class T>\nT Read(T a) {\n  return a;\n}\n"), [("Read", 4, 7)])

    def test_declspec_is_not_the_name(self):
        self.assertEqual(self.names("__declspec(noinline) int Run(void* p) {\n  return 1;\n}\n"), [("Run", 1, 3)])

    def test_a_detour_has_its_own_name(self):
        self.assertEqual(self.names("DEFINE_PLUGIN_DETOUR(AimAssist, float, OnAnalog, int a) {\n  return 1.f;\n}\n"), [("OnAnalog", 1, 3)])

    def test_known_header(self):
        names = [name for name, _, _ in self.names((KNOWN / "known.h").read_text())]
        self.assertEqual(names, ["NeverCalled", "Thing", "Used", "Unused", "NeverMade"])


class Section(unittest.TestCase):
    CODE = "int F() {\n  return 1;\n}\nint G() {\n  return 2;\n}\nint H() {\n  return 3;\n}\n"

    def section(self, dll: dict, tests: dict) -> str:
        with tempfile.TemporaryDirectory() as folder:
            (Path(folder) / "a.cpp").write_text(self.CODE, encoding="utf-8")
            keyed = lambda lines: {("a.cpp", number): state for number, state in lines.items()}
            return "\n".join(mod_section("AimAssist", keyed(dll), keyed(tests), Source(Path(folder)), ["a.cpp"], True))

    def test_each_function_is_in_the_list_it_belongs_to(self):
        text = self.section({1: State.YES, 2: State.YES, 3: State.YES, 4: State.NO, 5: State.NO, 6: State.NO}, {4: State.YES, 5: State.NO, 6: State.YES})
        never, partly, only_test, no_code = text.split("\n## AimAssist: ")[1:]
        self.assertIn("- `G`: 5\n  - 5: ``return 2;``", never)
        self.assertIn("None.", partly)
        self.assertIn("- `G`: 4, 6", only_test)
        self.assertIn("- `H`, Mods/AimAssist/Src/a.cpp:7-9", no_code)
        self.assertNotIn("`F`", never + only_test + no_code)
        self.assertIn("| **All** | 6 | 3 | 0 | 2 | 0 | 1 |", text)

    def test_a_line_after_the_end_of_the_file_is_not_the_mods(self):
        self.assertIn("| **All** | 1 | 1 | 0 | 0 | 0 | 0 |", self.section({1: State.YES, 10: State.PARTLY}, {}))

    def test_a_dll_without_data_is_said_so(self):
        self.assertIn("AimAssist.dll was not measured", self.section({}, {1: State.YES}))


class KnownProgram(unittest.TestCase):
    """The whole way: compiled, instrumented, run and read."""

    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        cls.addClassCleanup(cls.temporary.cleanup)
        top = Path(cls.temporary.name).resolve() / "with a space"
        top.mkdir()
        cls.builder = coverage.CoverageBuilder(top, KNOWN, top, build.compiler_environment())
        cls.builder.build_known = lambda folder: cls.builder.build_test(folder, "c++20", [KNOWN / "known.cpp"], [KNOWN])
        suite = lambda name, *command: Suite(name, "known", list(command), 1, PassLines("ALL PASSED"))
        suites = [suite("once", "test.exe"), suite("twice", "test.exe", "x"), suite("nothing", sys.executable, "-I", "-c", "print('PASS  a\\nALL PASSED')"),
                  suite("fails", "test.exe", "x", "y")]
        suites[3].checks = 2
        cls.runs = {run.result.name: run for run in coverage.measure(suites, cls.builder, "", lambda result: None)}

    def lines_of(self, *names: str) -> dict:
        return coverage.merge_program(self.builder, "known", [self.runs[name] for name in names])

    def test_every_marked_line(self):
        found = self.lines_of("once")
        for name in ("known.cpp", "known.h"):
            marked = {number: WORDS[word[1]] for number, line in enumerate((KNOWN / name).read_text().splitlines(), 1)
                      if (word := re.search(r"// (run|partly|never)$", line))}
            self.assertTrue(marked)
            self.assertEqual({number: found.get((name, number)) for number in marked}, marked)

    def test_two_runs_that_each_do_half_make_a_whole(self):
        line = next(n for n, text in enumerate((KNOWN / "known.cpp").read_text().splitlines(), 1) if "p_Runs > 1" in text)
        self.assertEqual(self.lines_of("twice")["known.cpp", line], State.PARTLY)
        self.assertEqual(self.lines_of("once", "twice")["known.cpp", line], State.YES)

    def test_a_pass_without_data_is_not_a_measurement(self):
        self.assertEqual(self.runs["nothing"].result.state, PASS)
        self.assertFalse(self.runs["nothing"].has_data)
        self.assertIn("no data", self.runs["nothing"].problem)

    def test_a_failed_suite_is_a_problem_and_has_its_reason(self):
        self.assertIn("only 1 checks ran", self.runs["fails"].problem)

    def test_good_runs_have_no_problem(self):
        self.assertEqual((self.runs["once"].problem, self.runs["twice"].problem), ("", ""))


if __name__ == "__main__":
    unittest.main()
