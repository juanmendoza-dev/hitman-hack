"""Grades the aimbot on the recordings, and says whether the worktree's build aims better than another one.

    scores.bat                  the worktree against the build in the game folder
    scores.bat --base <commit>  against another commit
    scores.bat --clips <folder with recordings>

Every press is played on its own, in a fresh start of the mod, so nothing a build does in one press reaches the next. Both
builds get the same presses, taken from the recording alone. The first run builds both, about a minute. The full report with
every press is tools/lab/out/scores/report.md. What the scores mean and can't tell: docs/reviews/lab-scores-impl.md.
Exit code: 0 compared, whatever the verdict, 2 couldn't compare.
"""
import argparse
import ctypes
import os
import sys
import time
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor
from dataclasses import dataclass
from functools import lru_cache
from pathlib import Path
from subprocess import CalledProcessError

sys.path.insert(0, str(Path(__file__).resolve().parent))
import benchmark
import score_compare as compare
from aim_presses import USER_UREF, Press, Rounds, find_people, list_presses
from aim_score import NEVER, Score, read_aim, samples_of, score
from build import REPO, BuildError, Missing, git
from lab import CLIPS, OUT, fresh
from recording import NotARecording, Recording
from replay import Player, PlayError, Suite, built_program
from score_compare import BETTER, MEASURES, MIXED, NEXT_HEAD, SAME, WORSE, Pair, Table

WORKERS = 7  # programs at once, of 12 threads
SUITE_WORKERS = 3  # other suites run at the same time
LAG, OTHER_LAG = 1, 2  # frames until the mouse shows on the screen: fitted to the recordings, and from an older game log
OLDEST = "bd5dd72 of 2026-12-21"  # the lab's own code needs what the mod has since then
SHOWN = 5  # changed presses in the short table
KNOWN, NONE, KILL = "known", "none", "kill"
WAYS = {
    KNOWN: ("Gain known", MEASURES),
    NONE: ("No gain yet", MEASURES),
    KILL: ("Target killed", [NEXT_HEAD, *(measure for measure in MEASURES if measure.field in ("stopped", "dropped_gain"))]),
}


@dataclass(frozen=True)
class Build:
    name: str
    program: Path
    options: tuple[str, ...] = ()


@dataclass
class Job:
    clip: Path
    press: Press
    builds: list[Build]
    lags: tuple[int, ...]


@dataclass
class Graded:
    clip: str
    press: Press
    scores: dict[tuple[str, str, int], Score]  # build, way, lag

    @property
    def where(self) -> str:
        return f"{int(self.press.time // 60)}:{self.press.time % 60:04.1f}, frame {self.press.first}" + (", your own" if self.press.is_own else "")


@lru_cache(maxsize=1)
def opened(clip: Path) -> Recording:
    return Recording(clip)


def ways(press: Press):
    """Name, options for the replay, and who dies without having done so in the recording."""
    gain = f"gain={press.gain:.6f}@{press.fov:.2f}"
    yield KNOWN, [gain], None
    yield NONE, [], None
    if press.victim is not None:
        yield KILL, [gain, f"kill={press.victim}@{press.kill_frame}"], press.victim


def grade(job: Job) -> Graded:
    """One press, every way, in every build. Runs in a process of its own."""
    press = job.press
    frames = {frame.sequence: frame for frame in opened(job.clip).frames(press.lead_in, press.last + 1)}
    find_people(press, list(frames.values()))
    out = Graded(job.clip.stem, press, {})
    for number, build in enumerate(job.builds):
        player = Player(build.program, job.clip, press.lead_in, press.last)
        for way, options, killed in ways(press):
            for lag in job.lags:
                name = f"{press.first}-{number}-{way}-{lag}-{os.getpid()}"
                try:
                    data, stops = player.play(name, "camera=steered", "dump=aim", f"press={press.first}-{press.last}", f"uref={USER_UREF:g}",
                                              f"lag={lag}", *options, *build.options)
                except PlayError as error:
                    raise PlayError(f"{build.name}, {out.clip}, {out.where}: {error}") from None
                steps = read_aim(data)
                out.scores[build.name, way, lag] = score(press, samples_of(press, frames, steps, killed), steps, stops[0][1] if stops else "")
    return out


def grade_all(jobs: list[Job], workers: int) -> list[Graded]:
    with ProcessPoolExecutor(min(workers, max(len(jobs), 1))) as pool:
        return list(pool.map(grade, jobs))


def tables(graded: list[Graded], base: str, new: str, lag: int) -> list[Table]:
    out = []
    for way, (title, measures) in WAYS.items():
        pairs = [Pair(press.clip, press.where, press.scores[base, way, lag], press.scores[new, way, lag])
                 for press in graded if (base, way, lag) in press.scores]
        for pair in pairs:
            if pair.base.view != pair.new.view:
                raise PlayError(f"{pair.clip}, {pair.where}: the builds don't start with the same camera")
        out.append(Table(title, pairs, measures))
    return out


# ---- What the user reads ----

def table_text(table: Table, names: tuple[str, str]) -> list[str]:
    lines = [f"{table.title:<28}{names[0]:>12}{names[1]:>12}{'counts from':>13}{'better':>8}{'worse':>7}"]
    for row in table.rows:
        limit = "1 press" if row.measure.is_failure else row.measure.text(row.measure.counts_from) if row.measure.unit != "s" else f"{row.measure.counts_from:.3f} s"
        lines.append(f"  {row.measure.name:<26}{row.typical(row.base):>12}{row.typical(row.new):>12}{limit:>13}{row.count(BETTER):>8}{row.count(WORSE):>7}"
                     f"  {'' if row.verdict == SAME else row.verdict}".rstrip())
    return lines


def change_text(change: compare.Change) -> str:
    base, new = (getattr(build, change.measure.field) for build in (change.pair.base, change.pair.new))
    if change.measure.is_failure:
        what = f"{change.measure.name.lower()}: {'no' if base else 'yes'}, before {'yes' if base else 'no'}"
    else:
        what = f"{change.measure.name.lower()}: {change.measure.text(new)}, before {change.measure.text(base)}"
    words = change.pair.new.words if change.size < 0 and change.measure.is_failure else ""
    return f"  {BETTER if change.size > 0 else WORSE}  {change.pair.clip}, {change.pair.where}: {what}" + (f" ({words})" if words else "")


def notes(all_tables: list[Table]) -> list[str]:
    lines = []
    if compare.is_identical(all_tables):
        return ["Every score of every press is identical in both builds."]
    changed = compare.biggest(all_tables, sys.maxsize)
    if changed:
        lines += [f"{len(changed)} presses changed by more than the limit" + (f". The {SHOWN} largest:" if len(changed) > SHOWN else ":")]
        lines += [change_text(change) for change in changed[:SHOWN]]
    else:
        lines.append("Some presses differ a little, none by enough to count.")
    against = compare.against(all_tables, compare.verdict(all_tables))
    if against:
        lines.append("Measures that don't agree with the verdict, with presses better : worse")
    for table in all_tables:
        rows = [f"{row.measure.name.lower()} {row.count(BETTER)}:{row.count(WORSE)}" for of, row in against if of is table]
        lines += [f"  {table.title}: {', '.join(rows)}"] if rows else []
    alone = [(table, [f"{row.measure.name.lower()} {row.only_base}:{row.only_new}" for row in table.rows if row.only_base or row.only_new]) for table in all_tables]
    if any(rows for _, rows in alone):
        lines.append("Not compared and not in the table, because only one build has a number there. Presses, first build : second build")
        lines += [f"  {table.title}: {', '.join(rows)}" for table, rows in alone if rows]
    for table in all_tables:
        if table.other_targets:
            lines.append(f"{table.title}: in {len(table.other_targets)} of {len(table.pairs)} presses the builds went for different people. Only failures count there.")
        gains = sum(bool(pair.base.start_gain) != bool(pair.new.start_gain) for pair in table.pairs)
        if gains:
            lines.append(f"{table.title}: in {gains} presses one build used the gain it was given and the other didn't.")
    return lines


def verdict_text(verdict: str, other: str) -> str:
    if verdict == other:
        return f"VERDICT: {verdict}. The same verdict with the mouse shown {OTHER_LAG} frames later instead of {LAG}."
    doubt = "but DON'T RELY ON IT" if {verdict, other} == {BETTER, WORSE} else "but not certain"
    return (f"VERDICT: {verdict}, {doubt}: with the mouse shown {OTHER_LAG} frames later instead of {LAG} it is {other}. "
            "Which of the two is right for the game isn't known.")


def cell(row: compare.Row, values: list[float]) -> str:
    return row.typical(values) if row.measure.is_failure else f"{row.typical(values)} / {row.worst_tenth(values)}"


def write_report(path: Path, facts: list[str], names: tuple[str, str], by_lag: dict[int, list[Table]], end: str):
    lines = ["# Aim scores", "", *facts, "", end, ""]
    for lag, lag_tables in by_lag.items():
        lines += [f"## The mouse shows {lag} frame(s) later: {compare.verdict(lag_tables)}", "", "```"]
        for table in lag_tables:
            lines += [*table_text(table, names), ""]
        lines += [*notes(lag_tables), "```", ""]
    lines += ["## Per recording", "", "Half of the presses are better than the first number, 9 in 10 better than the second.", ""]
    for table in by_lag[LAG]:
        clips = sorted({pair.clip for pair in table.pairs})
        lines += [f"| {table.title}, {names[1]} | " + " | ".join(clips) + " |", "|---" * (len(clips) + 1) + "|"]
        per_clip = [Table("", [pair for pair in table.pairs if pair.clip == clip], table.measures).rows for clip in clips]
        lines += [f"| {rows[0].measure.name} | " + " | ".join(cell(row, row.new) for row in rows) + " |" for rows in zip(*per_clip)]
        lines.append("")
    lines += ["## Every press", "", f"{names[0]} -> {names[1]}, one number where both are the same. The mouse shows {LAG} frame later.", ""]
    for table in by_lag[LAG]:
        lines += [f"### {table.title}", "", "| Press | Went for | " + " | ".join(m.name for m in table.measures) + " | Stopped because |", "|---" * (len(table.measures) + 3) + "|"]
        for pair in table.pairs:
            def both(field, text):
                base, new = text(getattr(pair.base, field)), text(getattr(pair.new, field))
                return base if base == new else f"{base} -> {new}"
            cells = [both(m.field, (lambda v: "yes" if v else "") if m.is_failure else m.text) for m in table.measures]
            words = both("words", lambda v: v.replace("|", "/"))
            lines.append(f"| {pair.clip}, {pair.where} | {both('first_target', lambda v: 'nobody' if v is None else f'NPC {v}')} | {' | '.join(cells)} | {words} |")
        lines.append("")
    path.write_text("\n".join(lines), encoding="utf-8")


def list_jobs(clips: list[Path], builds: list[Build], lags: tuple[int, ...]) -> tuple[list[Job], list[str]]:
    """And for each recording a line on what was scored and what was left out."""
    jobs, lines = [], []
    for clip in clips:
        listed = list_presses(Recording(clip))
        jobs += [Job(clip, press, builds, lags) for press in listed.presses]
        own = sum(press.is_own for press in listed.presses)
        left_out = ", ".join(f"{count} {why}" for why, count in listed.left_out.items())
        lines.append(f"{clip.stem}: {len(listed.presses)} presses" + (f", {own} of them your own" if own else "") + (f". Left out: {left_out}" if left_out else ""))
    return jobs, lines


def program_of(commit: str) -> Path:
    try:
        return built_program(commit)
    except BuildError as error:
        who = f"the mod of {commit[:8]}" if commit else "the worktree's mod"
        raise BuildError(f"{who} doesn't build in the lab" + (f". The oldest known to work is {OLDEST}" if commit else "") + f". The compiler says: {error}")


def run_for_user(arguments) -> int:
    start = time.monotonic()
    clips = sorted(arguments.clips.resolve().glob("*.hmrec"))
    if not clips:
        print(f"No recordings in {arguments.clips}")
        return 2
    try:
        commit = git(REPO, "rev-parse", "--verify", "--end-of-options", f"{arguments.base}^{{commit}}")
    except CalledProcessError:
        print(f"No commit {arguments.base} in {REPO}")
        return 2
    with ThreadPoolExecutor(2) as pool:
        base, new = pool.map(program_of, (commit, ""))
    names = commit[:8], "worktree"
    jobs, facts = list_jobs(clips, [Build(names[0], base), Build(names[1], new)], (LAG, OTHER_LAG))
    changed = " with uncommitted changes" if git(REPO, "status", "--porcelain", "--", "Mods/AimAssist") else ""
    game = ", the build in the game folder" if commit.startswith(benchmark.BASE) else ""
    facts = [f"Worktree: {git(REPO, 'branch', '--show-current')} {git(REPO, 'rev-parse', '--short=8', 'HEAD')}{changed}. Against: {names[0]}{game}.", *facts]
    print("\n".join(facts), flush=True)

    graded = grade_all(jobs, WORKERS)
    by_lag = {lag: tables(graded, *names, lag) for lag in (LAG, OTHER_LAG)}
    end = verdict_text(*map(compare.verdict, by_lag.values()))
    report = fresh(OUT / "scores") / "report.md"
    write_report(report, facts, names, by_lag, end)
    for table in by_lag[LAG]:
        print("", *table_text(table, names), sep="\n")
    print("", *notes(by_lag[LAG]), "", end, f"Every press: {report}  ({time.monotonic() - start:.0f} s)", sep="\n")
    return 0


# ---- As a suite of the lab ----

SUITE_ROUNDS = Rounds(every=0.2, start=0.1, held=1.0)  # many short presses in a short piece, each on its own
FAULTS = {"slow": ("a tenth of the strength", {"first_on"}), "far": ("turns 2.5 times too far", {"overshoot"}),
          "low": ("aims 20 cm low", {"settled_miss", "share_of_press"})}


def run_suite(arguments) -> int:
    suite, program, clip = Suite(), arguments.program.resolve(), arguments.clip.resolve()
    faults = FAULTS if arguments.faults else {}
    builds = [Build("base", program), Build("again", program)] + [Build(fault, program, (f"fault={fault}",)) for fault in faults]
    listed = list_presses(Recording(clip), SUITE_ROUNDS, arguments.first, arguments.last)
    own = sum(press.is_own for press in listed.presses)
    suite.expect(len(listed.presses) >= arguments.presses, f"{len(listed.presses)} presses, at least {arguments.presses} expected")
    suite.expect(own == arguments.own, f"{own} of them the user's own, {arguments.own} expected")
    graded = grade_all([Job(clip, press, builds, (LAG,)) for press in listed.presses], SUITE_WORKERS)

    again = tables(graded, "base", "again", LAG)
    suite.expect(compare.is_identical(again) and compare.verdict(again) == SAME, f"the same build against itself: {compare.verdict(again)}, {notes(again)[0]}")
    known = again[0]
    good = sum(not pair.base.never_there for pair in known.pairs if pair.base.first_on is not None)
    suite.expect(good >= arguments.presses // 2, f"it got to a head in {good} presses")
    deaths = sum(pair.base.next_head not in (None, NEVER) for pair in known.pairs)
    suite.expect(deaths >= arguments.deaths, f"after {deaths} deaths in the recording it got to the next head, at least {arguments.deaths} expected")
    for fault, (what, expected) in faults.items():
        found = tables(graded, "base", fault, LAG)
        worse = {row.measure.field for row in found[0].rows if row.verdict == WORSE}
        suite.expect(compare.verdict(found) == WORSE, f"planted: {what}: {compare.verdict(found)}")
        suite.expect(expected <= worse, f"planted: {what}: worse in {', '.join(sorted(worse)) or 'nothing'}")
        back = compare.verdict(tables(graded, fault, "base", LAG))
        suite.expect(back in (BETTER, MIXED), f"planted: {what}: without it {back}")
    return suite.end()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--base", default=benchmark.BASE, help="commit to compare with")
    parser.add_argument("--clips", type=Path, default=Path(CLIPS), help="folder with the recordings from the game")
    lab = parser.add_argument_group("for the lab's suites")
    lab.add_argument("--program", type=Path, help="a built replay program: print PASS and FAIL lines")
    lab.add_argument("--clip", type=Path)
    lab.add_argument("--from", dest="first", type=int, default=1, help="first frame")
    lab.add_argument("--to", dest="last", type=int, default=2**32 - 1, help="last frame")
    lab.add_argument("--presses", type=int, default=1, help="so many at least")
    lab.add_argument("--own", type=int, default=0, help="so many of them the user's own")
    lab.add_argument("--deaths", type=int, default=0, help="so many deaths in the recording with a next head after them, at least")
    lab.add_argument("--faults", action="store_true", help="make the aim worse in three ways, each has to be noticed")
    arguments = parser.parse_args()
    ctypes.windll.kernel32.SetErrorMode(3)  # inherited: a crashing program ends instead of opening a window
    try:
        return run_suite(arguments) if arguments.program else run_for_user(arguments)
    except (NotARecording, OSError, PlayError, BuildError, Missing) as error:
        print(f"Couldn't compare: {error}")
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
