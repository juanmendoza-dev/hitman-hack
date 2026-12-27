"""Turns the coverage tool's XML into the report: which lines of the mod ran, where, and which never did."""
import re
import xml.etree.ElementTree as ElementTree
from collections import Counter, defaultdict
from dataclasses import dataclass, field
from enum import IntEnum
from pathlib import Path

Line = tuple[str, int]  # file relative to the copied source, line number


class State(IntEnum):
    NO = 0
    PARTLY = 1  # some of the code on this line ran
    YES = 2


DLL, DLL_PARTLY, TEST, TEST_PARTLY, NEVER = "in the DLL", "partly in the DLL", "only in a test", "partly, only in a test", "never"
KINDS = [DLL, DLL_PARTLY, TEST, TEST_PARTLY, NEVER]


# ---- Reading ----

def read_lines(xml: Path, module: str, source: Path) -> dict[Line, State]:
    """What one program says about the mod's files. Empty if the module isn't in the data."""
    found: dict[Line, dict[tuple, State]] = defaultdict(dict)
    top = str(source).replace("/", "\\").lower() + "\\"
    for node in ElementTree.parse(xml).getroot().iter("module"):
        if node.get("name").lower() != module.lower():
            continue
        files = {f.get("id"): f.get("path")[len(top):].replace("\\", "/") for f in node.iter("source_file") if f.get("path").lower().startswith(top)}
        for function in node.iter("function"):
            spans = [(files[r.get("source_id")], int(r.get("start_line")), int(r.get("end_line")), State[r.get("covered").replace("partial", "partly").upper()])
                     for r in function.iter("range") if r.get("source_id") in files]
            if not spans:
                continue
            # Two versions of a template are the same source. Two functions that share a line aren't: a lambda that never
            # ran doesn't become run because the line it is written on did.
            identity = re.sub(r"<.*>$", "", function.get("name")), min(first for _, first, _, _ in spans)
            for file, first, last, state in spans:
                for number in range(first, last + 1):
                    versions = found[file, number]
                    versions[identity] = max(state, versions.get(identity, State.NO))
    return {line: states.pop() if len(states := set(versions.values())) == 1 else State.PARTLY for line, versions in found.items()}


def best(programs: list[dict[Line, State]]) -> dict[Line, State]:
    lines: dict[Line, State] = {}
    for program in programs:
        for line, state in program.items():
            lines[line] = max(state, lines.get(line, State.NO))
    return lines


def classify(dll: dict[Line, State], tests: dict[Line, State]) -> dict[Line, str]:
    in_dll = {State.YES: DLL, State.PARTLY: DLL_PARTLY}
    in_test = {State.YES: TEST, State.PARTLY: TEST_PARTLY}
    return {line: in_dll.get(dll.get(line)) or in_test.get(tests.get(line), NEVER) for line in dll.keys() | tests.keys()}


# ---- Functions in the source ----

@dataclass
class Function:
    name: str
    first: int
    last: int


def blank(text: str) -> str:
    """The same text with comments, strings and preprocessor lines as spaces."""
    pattern = r"//[^\n]*|/\*.*?\*/|\"(?:\\.|[^\"\\\n])*\"|(?<![0-9a-fA-F])'(?:\\.|[^'\\\n])+'|^[ \t]*#(?:[^\n]*\\\n)*[^\n]*"
    return re.sub(pattern, lambda m: re.sub(r"[^\n]", " ", m[0]), text, flags=re.S | re.M)


def matching(text: str, at: int) -> int:
    """The place of the brace that closes the one at this place."""
    depth = 0
    for i in range(at, len(text)):
        depth += (text[i] == "{") - (text[i] == "}")
        if depth == 0:
            return i
    return len(text) - 1


def function_name(header: str) -> str:
    """The name if this text before a brace starts a function's body, else ''."""
    if detour := re.match(r"\s*DEFINE_PLUGIN_DETOUR\s*\([^,]+,[^,]+,\s*(\w+)", header):
        return detour[1]
    header = re.sub(r"__declspec\s*\(\w+\)", "", header)
    plain = re.sub(r"^\s*template\s*<[^{]*?>(?=\s*[\w:]+[\s&*<])", "", header)
    if re.match(r"\s*(class|struct|enum|union|namespace)\b", plain):
        return ""
    while (shorter := re.sub(r"\([^()]*\)", "\0", plain)) != plain:
        plain = shorter
    found = re.match(r"[^\0=]*?((?:[\w~]+(?:<[^\0]*?>)?::)*(?:operator[^\w\0]+|operator [\w ]+|[\w~]+))\s*\0(?:[^=\0]|\0)*$", plain)
    return found[1].strip() if found else ""


def find_functions(text: str) -> list[Function]:
    """The function bodies in a C++ file. A guess from the braces, good enough for names and for finding what no program compiled."""
    text = blank(text)
    functions, start, at = [], 0, 0
    while at < len(text):
        if text[at] in ";}":
            start = at + 1
        elif text[at] == "{":
            header = re.sub(r"\b(public|private|protected)\s*:", " ", text[start:at])
            name, end = function_name(header), matching(text, at)
            is_member_value = name and re.match(r"\s*[,{]", text[end + 1:])
            if is_member_value or (not name and "=" in header):
                at = end
            elif name:
                first = start + len(text[start:at]) - len(text[start:at].lstrip())
                functions.append(Function(name, text.count("\n", 0, first) + 1, text.count("\n", 0, end) + 1))
                at, start = end, end + 1
            else:
                start = at + 1
        at += 1
    return functions


# ---- Text ----

def ranges(wanted: list[int], code: list[int]) -> list[tuple[int, int]]:
    """Runs of wanted lines with no other line of code in between."""
    place = {number: i for i, number in enumerate(code)}
    runs: list[tuple[int, int]] = []
    for number in wanted:
        if runs and place[number] == place[runs[-1][1]] + 1:
            runs[-1] = runs[-1][0], number
        else:
            runs.append((number, number))
    return runs


def repo_path(file: str) -> str:
    return f"Mods/Recorder/Src/{file[9:]}" if file.lower().startswith("recorder/") else f"Mods/AimAssist/Src/{file}"


def span(first: int, last: int) -> str:
    return str(first) if first == last else f"{first}-{last}"


@dataclass
class Source:
    """The copied files of one mod, and their functions."""
    folder: Path
    files: dict[str, list[str]] = field(default_factory=dict)
    functions: dict[str, list[Function]] = field(default_factory=dict)

    def read(self, file: str) -> list[str]:
        if file not in self.files:
            text = (self.folder / file).read_text(encoding="utf-8")
            self.files[file], self.functions[file] = text.splitlines(), find_functions(text)
        return self.files[file]

    def function_at(self, file: str, number: int) -> Function | None:
        self.read(file)
        return next((f for f in self.functions[file] if f.first <= number <= f.last), None)

    def never_compiled(self, lines: set[Line], files: list[str]) -> list[str]:
        """Functions without a single line of code in any program: nobody calls them, so they'd be in no other list."""
        found = []
        for file in files:
            self.read(file)
            found += [f"- `{f.name}`, {repo_path(file)}:{span(f.first, f.last)}" for f in self.functions[file]
                      if not any((file, number) in lines for number in range(f.first, f.last + 1))]
        return found


def table(kinds: dict[Line, str]) -> list[str]:
    count: dict[str, Counter] = defaultdict(Counter)
    for (file, _), kind in kinds.items():
        count[file][kind] += 1
    row = lambda name, c: f"| {name} | {c.total()} | {' | '.join(str(c[kind]) for kind in KINDS)} |"
    return ["| File | Lines of code | Run in the DLL | Partly run in the DLL | Run only in a test program | Partly, only in a test program | Never run |",
            "|---|---|---|---|---|---|---|",
            *[row(repo_path(file), count[file]) for file in sorted(count, key=lambda f: -count[f][NEVER])],
            row("**All**", sum(count.values(), Counter()))]


def by_function(kinds: dict[Line, str], wanted: set[str], source: Source, with_code: bool) -> list[str]:
    """The lines of these kinds, by file and function."""
    text = []
    for file in sorted({file for (file, _), kind in kinds.items() if kind in wanted}):
        code = sorted(number for f, number in kinds if f == file)
        lines = [number for number in code if kinds[file, number] in wanted]
        text += ["", f"### {repo_path(file)}: {len(lines)} lines", ""]
        groups: dict[tuple, list[int]] = defaultdict(list)
        for number in lines:
            function = source.function_at(file, number)
            groups[(function.first, function.last, f"`{function.name}`") if function else (0, 0, "Outside functions")].append(number)
        for (first, last, name), numbers in sorted(groups.items()):
            whole = [n for n in code if first <= n <= last] == numbers
            if whole:
                text.append(f"- {name} {span(first, last)}: **all of it**, {len(numbers)} lines")
                continue
            runs = ranges(numbers, code)
            text.append(f"- {name}: {', '.join(span(*run) for run in runs)}")
            if with_code:
                text += [f"  - {span(*run)}: ``{source.read(file)[run[0] - 1].strip()[:110]}``" for run in runs]
    return text or ["", "None."]


def mod_section(name: str, dll: dict[Line, State], tests: dict[Line, State], source: Source, files: list[str], complete: bool) -> list[str]:
    """Everything about one mod. files: its own source, which can be fewer than the files compiled into its DLL."""
    # The compiler puts some code of its own one line after the end of a file.
    kinds = {(file, number): kind for (file, number), kind in classify(dll, tests).items() if number <= len(source.read(file))}
    own = {line: kind for line, kind in kinds.items() if line[0] in files}
    borrowed = sorted({file for file, _ in kinds} - set(files))
    text = ["", f"## {name}", ""]
    if not dll:
        text += [f"**{name}.dll was not measured.** Only the columns about test programs mean something.", ""]
    text += table(kinds)
    if borrowed:
        text += ["", f"{', '.join(map(repo_path, borrowed))}: here only as far as {name}.dll ran it. Its lines are listed with its own mod."]
    unmeasured = source.never_compiled(set(own), files)
    text += ["", f"## {name}: never run", "", "By no test, neither in the DLL nor in a test program.", *by_function(own, {NEVER}, source, True)]
    text += ["", f"## {name}: partly run", "", "Some of the code on the line ran, not all: one side of a condition, or a lambda that wasn't called.",
             *by_function(own, {DLL_PARTLY, TEST_PARTLY}, source, True)]
    text += ["", f"## {name}: run only in a test program", "", f"Never run inside the real {name}.dll.", *by_function(own, {TEST, TEST_PARTLY}, source, False)]
    text += ["", f"## {name}: no code in any program" + ("" if complete else " that was measured"), "",
             "Functions nothing calls while the game runs, so the compiler left them out. Some are used only while compiling. They are in no number above.", "", *(unmeasured or ["None."])]
    return text
