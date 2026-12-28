"""Replays a recording of the game into the real AimAssist.dll and says what the mod did.

    replay.bat <clip.hmrec>                        the whole clip
    replay.bat <clip.hmrec> --from 2600 --to 3400  some frames of it

It plays the clip twice: as it was recorded, for the ESP, the skeletons and the head reads, and with the aimbot turning the
camera, its button held every few seconds and whenever the user held the right mouse button. The first run builds the mod,
which takes about a minute; later ones only when a source file changed.

What it can't show: the NPCs don't react to 47, and NPCs that weren't recorded are missing. See docs/reviews/lab-replay-impl.md.
Exit code: 0 the mod read what is in the clip, 1 it didn't, 2 the clip can't be played.
"""
import argparse
import hashlib
import math
import re
import subprocess
import sys
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from benchmark import commit_builder
from build import REPO, TOOLS, BuildError, Builder, Missing, compiler_environment, git
from lab import OUT, SDK, copy_recorder, copy_source, fresh
from recording import FAR_MARK, PAUSED, PLAYING, TESTED, Frame, NotARecording, Recording
from replay_aim import OVER_THE_JOINT, AimReport
from replay_compare import HEAD_ONLY, OTHER_FAILURE, SAME_FAILURE, CameraModelCheck, Comparison, read_steps

PLAY_TIMEOUT = 300
FAULTS = {
    "shift": ("wide=1", "the NPCs one frame late", {"lists", "heads", "joints"}),
    "swap": ("wide=1", "two NPCs swapped", {"lists", "heads", "joints"}),
    "gain": ("camera=mouse", "the camera's gain 10% off", {"model"}),
    "clear": ("wide=1", "the scene clear dropped", {"clears", "held"}),
}
MIN_LOCKS_MEASURED = 1
MAX_AIM_OFF = 0.5  # degrees, the median of a settled lock. The mod leaves 6 cm alone: 0.3 degrees at 11 m
MAX_GAIN_OFF = 0.03  # share


class PlayError(Exception):
    """The replay program didn't get through the clip."""


def option(options: tuple[str, ...], name: str, default: str) -> str:
    return next((o.split("=", 1)[1] for o in options if o.startswith(name + "=")), default)


@dataclass
class Player:
    """The replay program and the part of a clip it plays."""
    program: Path
    clip: Path
    first: int
    last: int

    def play(self, name: str, *options: str) -> tuple[bytes, list[tuple[int, str]]]:
        """The dump, and in which frames the aimbot stopped and why, in its own words."""
        dump = self.program.parent / f"{self.clip.stem}-{self.first}-{name}.dump"
        command = [str(self.program), "AimAssist.dll", str(self.clip), str(dump), f"first={self.first}", f"last={self.last}", *options]
        done = subprocess.run(command, cwd=self.program.parent, capture_output=True, text=True, errors="replace", timeout=PLAY_TIMEOUT)
        if done.returncode or "REPLAYED" not in done.stdout:
            last_words = (done.stdout.splitlines() or ["it said nothing"])[-1].strip()
            raise PlayError(f"{last_words} (exit code {done.returncode & 0xFFFFFFFF:X})")
        data = dump.read_bytes()
        dump.unlink()
        stops = re.findall(r"^STOPPED (\d+) (.*?)[ |]*$", done.stdout, re.M)
        return data, [(int(frame), words) for frame, words in stops]


@dataclass
class ClipNotes:
    """What is and isn't in the frames themselves."""
    frames: int = 0
    playing: int = 0
    paused: int = 0
    loading: int = 0
    start: float = math.nan
    end: float = 0.0
    npc_frames: int = 0
    ray_frames: int = 0
    most_missing: int = 0
    scene_clears: int = 0
    scene: int | None = None
    marks: list = field(default_factory=list)

    def add(self, frame: Frame):
        self.frames += 1
        self.start = frame.time if math.isnan(self.start) else self.start
        self.end = frame.time
        self.scene_clears += self.scene not in (None, frame.scene)
        self.scene = frame.scene
        self.marks += frame.marks
        if not frame.flags & PLAYING:
            self.paused += bool(frame.flags & PAUSED)
            self.loading += not frame.flags & PAUSED
            return
        self.playing += 1
        self.npc_frames += len(frame.npcs)
        self.ray_frames += sum(npc.ray_state == TESTED for npc in frame.npcs)
        self.most_missing = max(self.most_missing, frame.npcs_in_range - len(frame.npcs))

    @property
    def usable_marks(self) -> int:
        return sum(mark.state == 1 and mark.angle <= FAR_MARK for mark in self.marks)


class Run:
    """One way of playing the clip, and what came of it."""

    def __init__(self, player: Player, header: dict[str, str], name: str, *options: str):
        camera = option(options, "camera", "recorded")
        self.data, stops = player.play(name, *options)
        self.comparison = Comparison(header, camera, "wide=1" in options)
        self.aim = AimReport(stops) if camera == "steered" else None
        self.steps = read_steps(self.data)

    def add(self, frame: Frame):
        step = next(self.steps, None)
        self.comparison.add(frame, step)
        if self.aim and step:
            self.aim.add(frame, step)


def compare(recording: Recording, player: Player, runs: list[Run]) -> ClipNotes:
    """Decodes the clip once for all runs."""
    notes = ClipNotes()
    for frame in recording.frames(player.first, player.last):
        notes.add(frame)
        for run in runs:
            run.add(frame)
    for run in runs:
        run.comparison.steps.expect(next(run.steps, None) is None, "more frames than the clip has", player.last)
    return notes


# ---- As a suite of the lab ----

class Suite:
    def __init__(self):
        self.failed = 0

    def expect(self, good: bool, what: str):
        print(f"{'PASS' if good else 'FAIL'}  {what}", flush=True)
        self.failed += not good

    def expect_same(self, comparison: Comparison, how: str):
        for check in comparison.checks:
            self.expect(check.is_good, f"{how}: {check.text()}")

    def end(self) -> int:
        print(f"{'FAILED' if self.failed else 'ALL PASSED'} ({self.failed} failed)")
        return self.failed != 0


def found_by(comparison: Comparison) -> set[str]:
    """Names of the checks that went red. "model": the mouse no longer explains the camera."""
    red = {name for name, check in vars(comparison).items() if check in comparison.checks and not check.is_good}
    return red | ({"model"} if comparison.caught_up else set())


def expect_faults_noticed(suite: Suite, recording: Recording, player: Player):
    for fault, (options, what, expected) in FAULTS.items():
        run = Run(player, recording.header, fault, options, f"fault={fault}")
        compare(recording, player, [run])
        missing = expected - found_by(run.comparison)
        suite.expect(not missing, f"planted: {what}: noticed by {', '.join(sorted(expected - missing)) or 'nothing'}"
                     + (f", NOT by {', '.join(sorted(missing))}" if missing else ""))


def run_suite(arguments, recording: Recording, player: Player) -> int:
    suite = Suite()
    seen = Run(player, recording.header, "wide", "wide=1")
    runs = [seen, Run(player, recording.header, "plain")]
    model = Run(player, recording.header, "mouse", "camera=mouse") if arguments.mouse else None
    aim = Run(player, recording.header, "aim", "camera=steered", *aim_options(arguments)) if arguments.aim else None
    compare(recording, player, runs + [run for run in (model, aim) if run])

    suite.expect_same(seen.comparison, "everything in range")
    suite.expect_same(runs[1].comparison, "the mod's own settings")
    suite.expect(player.play("again", "wide=1")[0] == seen.data, "played twice, the same to the last bit")
    if model:
        suite.expect(not model.comparison.caught_up and model.comparison.camera.is_good, CameraModelCheck(model.comparison).text())
    if aim:
        suite.expect_same(aim.comparison, "steered")
        expect_aim(suite, aim.aim, arguments.locks)
        suite.expect(player.play("aim-again", "camera=steered", *aim_options(arguments))[0] == aim.data, "steered twice, the same to the last bit")
    if arguments.faults:
        expect_faults_noticed(suite, recording, player)
    return suite.end()


def aim_options(arguments) -> list[str]:
    return ["aim=recorded", "stored=1"] if arguments.aim == "recorded" else ["aim=often"]


def expect_aim(suite: Suite, aim: AimReport, locks: int):
    suite.expect(len(aim.settled) >= locks, f"the aimbot settled on {len(aim.settled)} NPCs in {aim.presses} presses, at least {locks} expected")
    suite.expect(aim.share(0.5) <= MAX_AIM_OFF, f"half the time at most {aim.share(0.5):.2f} deg off the aim point over the recorded head, never over {aim.share(1):.2f}")
    suite.expect(aim.gain_off <= MAX_GAIN_OFF, f"the gain it uses is {aim.gain_off * 100:.1f}% off the one in the clips")


# ---- For the user ----

def source_stamp(sdk: Path, commit: str = "") -> str:
    """Changes with every file the replay program is built from. commit: the full hash, when the mod isn't the worktree's."""
    digest = hashlib.sha256(git(sdk, "rev-parse", "HEAD").encode() + git(sdk, "diff", "HEAD", "--", "ZHMModSDK").encode() + commit.encode())
    folders = [REPO / "Mods/Recorder", TOOLS / "lab", TOOLS / "perf"] + ([] if commit else [REPO / "Mods/AimAssist"])
    for path in sorted(p for folder in folders for p in folder.rglob("*") if p.suffix in (".cpp", ".h", ".txt") or p.name == "build.py"):
        if OUT not in path.parents:
            digest.update(str(path.relative_to(REPO)).encode() + path.read_bytes())
    return digest.hexdigest()


def built_program(commit: str = "") -> Path:
    """The replay program with the worktree's mod, or with the one of a commit (full hash). Built again only when a source changed."""
    folder, sdk = OUT / ("replay-commit" if commit else "replay"), Path(SDK)
    program, stamp_file, stamp = folder / "build/replay/bench.exe", folder / "stamp.txt", source_stamp(sdk, commit)
    if program.exists() and stamp_file.exists() and stamp_file.read_text() == stamp:
        return program
    print(f"Building the mod{f' of {commit[:8]}' if commit else ''}, about a minute...", flush=True)
    fresh(folder)
    if commit:
        builder = commit_builder(sdk, commit, folder / "build", compiler_environment())
    else:
        copy_source(sdk, folder / "src")
        builder = Builder(sdk, folder / "src", folder / "build", compiler_environment())
    copy_recorder(REPO, builder.source / "Recorder")
    builder.need("replay")
    stamp_file.write_text(stamp)
    return program


def seconds(value: float) -> str:
    return f"{value:.1f} s" if value < 60 else f"{int(value // 60)} min {value % 60:.0f} s"


def share(part: int, whole: int) -> str:
    return f"1 in {whole / part:.0f}" if part else "none"


def summary(player: Player, notes: ClipNotes, plain: Comparison, model: Comparison, aim: Run) -> str:
    fed = plain.fed
    failed = fed[SAME_FAILURE] + fed[OTHER_FAILURE]
    good = plain.is_good and aim.comparison.is_good
    lines = [
        f"{player.clip.name}: {notes.frames:,} frames, {seconds(notes.end - notes.start)}. "
        f"{notes.playing:,} in play, {notes.paused:,} paused, {notes.loading:,} loading, {notes.scene_clears} scene change(s)", "",
        "Did the mod read what the clip has? " + ("NO, see the WRONG lines." if not good else "Yes." if notes.playing else "The game never ran in these frames."),
        *[f"  {check.text()}" for check in plain.checks if not check.is_good],
        *[f"  steered, {check.text()}" for check in aim.comparison.checks if not check.is_good],
        f"  {plain.heads.count:,} heads and {plain.figures_shown:,} drawn skeletons, at most "
        f"{max(plain.heads.worst, plain.joints.worst, plain.held.worst) * 1000:.2f} mm off.",
        "", "What the mod did",
        f"  ESP: {plain.lists_seen / max(plain.updates, 1):.1f} boxes and {plain.figures_shown / max(plain.updates, 1):.1f} skeletons a frame on average.",
        *[f"  {line}" for line in aim_lines(aim.aim)],
        "", "Gaps, kept as gaps",
        f"  {fed[HEAD_ONLY]:,} times an NPC had a recorded head but no skeleton. The mod gets no skeleton there either.",
        f"  {failed:,} bone reads failed in the game and fail here too" + (f", {fed[OTHER_FAILURE]} of them for another reason." if fed[OTHER_FAILURE] else "."),
        *([f"  {plain.held_views:,} frames have no camera of their own (pause, loading). The last one is held and the mod gets no update."] if plain.held_views else []),
        f"  Up to {notes.most_missing} NPCs in range weren't recorded at all.",
        f"  Rays: {share(notes.ray_frames, notes.npc_frames)} NPC frames was tested. All others are \"not tested\", not \"visible\".",
        f"  Marks: {len(notes.marks)}, {notes.usable_marks} of them good enough to count (ok, under {FAR_MARK:.0f} deg off).",
        "", "Camera model", f"  {CameraModelCheck(model).text()}.",
    ]
    return "\n".join(lines)


def aim_lines(aim: AimReport) -> list[str]:
    lines = [f"Aimbot: {aim.presses} presses, {len(aim.locks)} locks."]
    if aim.off:
        lines.append(f"  Once settled, half the time at most {aim.share(0.5):.2f} deg off the mod's aim point, {OVER_THE_JOINT * 100:.0f} cm over "
                     f"the recorded head joint, 95% of the time {aim.share(0.95):.2f}.")
    if aim.ends:
        lines.append("  Locks ended: " + ", ".join(f"{reason} {count}x" for reason, count in aim.ends.most_common()) + ".")
    if aim.stops:
        said = Counter(words for _, words in aim.stops)
        first = {words: frame for frame, words in reversed(aim.stops)}
        lines.append("  Stopped by itself, in its own words:")
        lines += [f"    {count}x {words}, first in frame {first[words]}" for words, count in said.most_common()]
    if not math.isnan(aim.gain_off):
        lines.append(f"  Its own gain is {aim.gain_off * 100:.1f}% off the one in the clips.")
    return lines


def run_for_user(recording: Recording, player: Player) -> int:
    plain = Run(player, recording.header, "plain")
    model = Run(player, recording.header, "mouse", "camera=mouse")
    aim = Run(player, recording.header, "aim", "camera=steered", "aim=often")
    notes = compare(recording, player, [plain, model, aim])
    print(summary(player, notes, plain.comparison, model.comparison, aim))
    return 0 if plain.comparison.is_good and aim.comparison.is_good else 1


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("clip", type=Path)
    parser.add_argument("--from", dest="first", type=int, default=1, help="first frame")
    parser.add_argument("--to", dest="last", type=int, default=2**32 - 1, help="last frame")
    lab = parser.add_argument_group("for the lab's suites")
    lab.add_argument("--program", type=Path, help="a built replay program: print PASS and FAIL lines")
    lab.add_argument("--mouse", action="store_true", help="the recorded mouse has to explain the whole camera movement")
    lab.add_argument("--aim", choices=["recorded", "often"], help="steer the camera with the aimbot too")
    lab.add_argument("--locks", type=int, default=MIN_LOCKS_MEASURED, help="on so many NPCs at least")
    lab.add_argument("--faults", action="store_true", help="plant mistakes in the replay, each has to be noticed")
    arguments = parser.parse_args()
    try:
        recording = Recording(arguments.clip)
        if arguments.program:
            return run_suite(arguments, recording, Player(arguments.program.resolve(), arguments.clip.resolve(), arguments.first, arguments.last))
        return run_for_user(recording, Player(built_program(), arguments.clip.resolve(), arguments.first, arguments.last))
    except (NotARecording, OSError, PlayError, BuildError, Missing) as error:
        print(f"can't play {arguments.clip.name}: {error}")
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
