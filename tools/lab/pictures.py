"""Draws what the mod puts on the screen, and says when that has changed.

    pictures.bat                           the made-up scenes, compared with the saved pictures
    pictures.bat --recordings              also four pictures from each recording
    pictures.bat --recordings --frames 2600 3400 --clip <clip.hmrec>    these frames of one recording
    pictures.bat --accept [scene ...]      the new pictures are right: save them, all or only these scenes

The page with every picture is tools/lab/out/pictures/pictures.html. The saved pictures are in tools/lab/pictures and only
--accept writes there. Pictures from recordings are never saved. How it works and what a picture can't show:
docs/reviews/lab-pictures-impl.md.
Exit code: 0 nothing changed, 1 something did, 2 couldn't draw.
"""
import argparse
import ctypes
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build import BuildError, Missing
from lab import CLIPS, OUT, fresh
from picture import NotAPicture, Picture, draw, encode_png, png_bytes, read_png, read_shot, take
from picture_compare import compare, difference_picture
from picture_frames import clip_pictures
from picture_page import Entry, Section, write_page
from recording import NotARecording
from replay import PlayError, Suite, built_program

SAVED = Path(__file__).resolve().parent / "pictures"
TIMEOUT = 60
WORKERS = 4
GAP = 24  # pixels between old, new and difference


# ---- Drawing the made-up scenes ----

def run_program(program: Path, *arguments: str) -> str:
    done = subprocess.run([str(program), "AimAssist.dll", "picture", *arguments], cwd=program.parent, capture_output=True, text=True,
                          errors="replace", timeout=TIMEOUT)
    if done.returncode:
        last_words = (done.stdout.splitlines() or ["it said nothing"])[-1].strip()
        raise PlayError(f"{' '.join(arguments[:1]) or 'the list of scenes'}: {last_words} (exit code {done.returncode & 0xFFFFFFFF:X})")
    return done.stdout


def draw_scene(program: Path, name: str) -> Picture:
    path = program.parent / f"{name}.shot"
    run_program(program, name, str(path))
    text = path.read_text(encoding="utf-8")
    path.unlink()
    return take(read_shot(text))


def draw_scenes(program: Path) -> dict[str, Picture]:
    names = run_program(program).split()
    with ThreadPoolExecutor(WORKERS) as pool:
        return dict(zip(names, pool.map(lambda name: draw_scene(program, name), names)))


# ---- Against the saved ones ----

@dataclass
class Verdict:
    name: str
    new: Picture | None
    old: Picture | None
    problem: str  # empty when nothing changed


def judge(name: str, new: Picture | None) -> Verdict:
    path = SAVED / f"{name}.png"
    if not path.exists():
        return Verdict(name, new, None, "not saved yet, look at it and run pictures.bat --accept")
    try:
        old, pixels = read_png(path.read_bytes())
    except NotAPicture as error:
        return Verdict(name, new, None, f"the saved picture can't be read: {error}")
    if new is None:
        return Verdict(name, None, old, "saved, but there is no such scene")
    if pixels != draw(old):
        return Verdict(name, new, old, "the saved picture doesn't show its own lines")
    comparison = compare(old, new)
    return Verdict(name, new, old, "" if comparison.is_same else comparison.text())


def judge_all(drawn: dict[str, Picture]) -> list[Verdict]:
    saved = sorted(path.stem for path in SAVED.glob("*.png"))
    return [judge(name, drawn.get(name)) for name in [*drawn, *(name for name in saved if name not in drawn)]]


def side_by_side(pictures: list[Picture]) -> bytes:
    """One PNG with the pictures next to each other."""
    height, line = max(p.height for p in pictures), bytes([90] * 3 * GAP)
    drawn = [(p, draw(p)) for p in pictures]
    rows = [line.join(pixels[3 * p.width * y:3 * p.width * (y + 1)].ljust(3 * p.width, b"\0") for p, pixels in drawn) for y in range(height)]
    return encode_png(sum(p.width for p in pictures) + GAP * (len(pictures) - 1), height, b"".join(rows))


def write_results(out: Path, verdicts: list[Verdict]) -> list[Section]:
    """The new pictures, old, new and difference of the changed ones, and what goes on the page."""
    changed = Section("Changed", "Orange: gone. Blue: new. Pink: another colour. Dark grey: the same as before.")
    same = Section("Made-up scenes", "The same as the saved pictures.")
    for verdict in verdicts:
        if verdict.new:
            (out / f"{verdict.name}.png").write_bytes(png_bytes(verdict.new))
        views = [("", verdict.new or verdict.old)]
        if verdict.problem and verdict.new and verdict.old:
            views = [("old", verdict.old), ("new", verdict.new), ("difference", difference_picture(verdict.old, verdict.new))]
            (out / f"{verdict.name}-old-new-difference.png").write_bytes(side_by_side([picture for _, picture in views]))
        if verdict.new or verdict.old:
            entry = Entry(verdict.name, (verdict.new or verdict.old).what, views, verdict.problem)
            (changed if verdict.problem else same).entries.append(entry)
    return [changed, same]


def facts(verdicts: list[Verdict]) -> str:
    bad = sum(bool(v.problem) for v in verdicts)
    return f"{bad} of {len(verdicts)} pictures changed." if bad else f"All {len(verdicts)} pictures are as saved."


# ---- As a suite of the lab ----

def run_suite(program: Path, out: Path) -> int:
    suite, out = Suite(), fresh(out)
    try:
        drawn, again = draw_scenes(program), draw_scenes(program)
    except (PlayError, NotAPicture, subprocess.TimeoutExpired) as error:
        suite.expect(False, str(error))
        return suite.end()
    verdicts = judge_all(drawn)
    write_page(out / "pictures.html", facts(verdicts), write_results(out, verdicts))
    for verdict in verdicts:
        where = f". See {verdict.name}-old-new-difference.png" if verdict.problem and verdict.new and verdict.old else ""
        suite.expect(not verdict.problem, f"{verdict.name}: {verdict.problem or 'as saved'}{where}")
    different = [name for name, picture in drawn.items() if png_bytes(picture) != png_bytes(again[name])]
    suite.expect(not different, f"drawn twice, {'not the same: ' + ', '.join(different) if different else 'the same to the last byte'}")
    print(f"The page and the pictures: {out}")
    return suite.end()


# ---- For the user ----

def accept(drawn: dict[str, Picture], names: list[str]):
    """Makes the new pictures the saved ones. Leaves a file alone when nothing in it would change for a reader."""
    SAVED.mkdir(exist_ok=True)
    for verdict in judge_all(drawn):
        if names and verdict.name not in names:
            continue
        path = SAVED / f"{verdict.name}.png"
        if verdict.new is None:
            path.unlink()
            print(f"dropped   {verdict.name}: there is no such scene any more")
        elif verdict.problem or verdict.old.what != verdict.new.what:
            path.write_bytes(png_bytes(verdict.new))
            print(f"accepted  {verdict.name}: {verdict.problem or 'another description'}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--accept", nargs="*", metavar="SCENE", help="save the new pictures")
    parser.add_argument("--recordings", action="store_true", help="draw scenes from the recordings too")
    parser.add_argument("--clip", type=Path, help="only this recording")
    parser.add_argument("--frames", type=int, nargs="+", help="these frames of --clip")
    parser.add_argument("--clips", type=Path, default=Path(CLIPS), help="folder with the recordings")
    lab = parser.add_argument_group("for the lab's suite")
    lab.add_argument("--program", type=Path, help="a built scenario program: print PASS and FAIL lines")
    lab.add_argument("--out", type=Path, default=OUT / "pictures", help="folder for the page and the pictures. It is emptied first")
    arguments = parser.parse_args()
    if arguments.program:
        return run_suite(arguments.program.resolve(), arguments.out.resolve())
    if arguments.frames and not arguments.clip:
        parser.error("--frames needs --clip")
    ctypes.windll.kernel32.SetErrorMode(3)
    try:
        return run_for_user(arguments, parser)
    except (NotARecording, NotAPicture, OSError, PlayError, BuildError, Missing, subprocess.TimeoutExpired) as error:
        print(f"can't draw: {error}")
        return 2


def run_for_user(arguments, parser: argparse.ArgumentParser) -> int:
    program = built_program()
    drawn = draw_scenes(program)
    if arguments.accept is not None:
        if unknown := set(arguments.accept) - set(drawn) - {path.stem for path in SAVED.glob("*.png")}:
            parser.error(f"no scene {', '.join(sorted(unknown))}. There is: {', '.join(drawn)}")
        accept(drawn, arguments.accept)
    verdicts = judge_all(drawn)
    out = fresh(arguments.out)
    sections = write_results(out, verdicts)
    if arguments.recordings or arguments.clip:
        clips = [arguments.clip.resolve()] if arguments.clip else sorted(arguments.clips.glob("*.hmrec"))
        entries = []
        for name, picture in clip_pictures(program, clips, arguments.frames):
            (out / f"{name}.png").write_bytes(png_bytes(picture))
            entries.append(Entry(name, picture.what, [("", picture)]))
        sections.append(Section("From your recordings", "Real NPCs and the real camera, drawn by the mod in the lab. Never saved and never in the repo.", entries))
    write_page(out / "pictures.html", facts(verdicts), sections)
    for verdict in verdicts:
        print(f"{'CHANGED' if verdict.problem else 'same':<9} {verdict.name}{': ' + verdict.problem if verdict.problem else ''}")
    print(f"\n{facts(verdicts)}\nPage: {out / 'pictures.html'}")
    return int(any(v.problem for v in verdicts))


if __name__ == "__main__":
    raise SystemExit(main())
