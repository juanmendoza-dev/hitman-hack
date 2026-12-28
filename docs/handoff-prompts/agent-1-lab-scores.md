# Agent 1: aim scores

## Role

You are the implementer for Hitman Hacks, a single-player, offline-only mod for HITMAN World of Assassination, built as
an internal DLL on ZHMModSDK. The user doesn't write C++. Make the test lab grade the aimbot on the user's recordings
and compare the grades of two builds, so that a change to the aimbot can be called better or worse before the user
plays it. A score that looks exact and is wrong is worse than no score: it would decide which build gets installed.

Ground rules, never break them:

1. Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
   anything that talks to the game's servers.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. Never install into the game folder, never launch the game.
4. Never push to the upstream ZHMModSDK remote.

## The user may be away

Take the sensible default on small things and note it in the report. Stop and ask only for an install or download, or a
change to the scope below. This task is approved: skip brainstorming and plan approval.

## Where the code lives

All mod code is in `C:\Users\superCookie\Desktop\hitman hacks` (`Mods/`, `sdk/`), pushed to `origin`. The SDK clone
`C:\Users\superCookie\projects\hitman-aim\ZHMModSDK` stays on branch `hitman-hack` and gets no commits from you.
`PROJECT.md`, "Where the code lives", has the rest.

Work in your own worktree: from the repo run `gwt new scores`, work and run the lab there, and `gwt land scores` when
done. Don't edit `PROJECT.md`: put the entry you would have added at the end of your report.

## Read first

- `docs/specs/test-lab-roadmap.md` (this is stage 6) and `docs/reviews/lab-replay-impl.md` (what a replay can't tell,
  the camera model, the two ways the aimbot throws away a right gain).
- `tools/lab/replay.py`, `replay_aim.py`, `replay.cpp`, `replay_compare.py`, and `benchmark.py`, which already builds
  the mod from a commit and compares it with the worktree (`commit_builder`).
- Entry 50 and entries 69 to 73 of `PROJECT.md`.

## The clips

In `C:\Users\superCookie\projects\hitman-aim\recordings` (three `.hmrec`, 2026-12-27). Never commit a clip or a piece
of one: the repo is public. Without them the suites report SKIP, and the made-up clip keeps the code tested.

## What exists, and what it isn't

- `replay_aim.py` already counts presses, locks, why each lock ended, degrees off once settled and the gain error. It
  says itself that this is not a score. Build on it.
- Presses: clip 2 has two real ones. The rest are scripted (`aim=often`: held from 0.8 s to 2.5 s of every 2.5 s).
- NPCs don't react and die when they died in the recording. 47 walks the recorded path.
- The camera model shows mouse input 1 frame later and was fitted to these clips. The made-up scenes use 2 frames,
  from a 2026-12-16 game log.
- Recoil is not modelled in a replay.

Not checked: whether `replay.cpp` and the stand-in build against the mod's older commits, and whether `benchmark.py`'s
`BASE` is still the build in the game folder (`PROJECT.md` entry 49 says `recoil` `ff79c34d`, an SDK-clone hash;
`docs/mod-commit-map.txt` maps it). Check both.

## The task

1. **Scores, per press and summed up.** At least: time from press to first on the head; time until it stays there;
   overshoot; share of locked time on the head; how far off once settled; time to the next head after a target dies;
   presses that never got there; times the mod stopped itself or dropped its gain. State each definition and unit.
2. **"On the head" is an angle that depends on distance.** Choose a head size, say where it comes from, and label it as
   an assumption. The joint is what was recorded, not a hitbox. Call nothing a "hit" or "hit rate": no shot is fired.
3. **Fair comparison.** Both builds get the same clips, frames, presses and starting settings. Press times never depend
   on what a build does. One press that makes a build drop its gain must not silently change the score of every later
   press: isolate presses, or report it clearly. Compare press by press, so that one large outlier can't hide in an
   average or make one.
4. **One command**, `tools\lab\scores.bat`, that compares the worktree with a commit (default: the build in the game
   folder) and ends with a short plain table and a verdict: better, worse, the same, or mixed. Mixed is the honest
   answer when the measures disagree. Say how large a difference has to be before it counts, and why.
5. **How much to trust it.** Score again with the mouse shown 2 frames later instead of 1. If the verdict between two
   builds changes with that, the command says so.
6. **A suite in `run.bat`** on short excerpts. The full comparison stays in its own command.
7. **Today's baseline** for the current build on all three clips, in the report.

Don't change or tune the mod, not even for the gain bugs. If the scores show a problem, report it.

## Constraints

- Change `tools/`, `docs/` and `.gitignore` only. No edits under `Mods/`, `sdk/` or in the SDK clone.
- No installing, no downloads. Never run two lab runs at once.
- Not in this task: chams, scene pictures, the gain fix.

## Done

- The same build against itself scores identically and the verdict is "the same".
- A deliberately slower aim, in a temporary copy of the mod, scores worse. So does one that overshoots, and one that
  aims 20 cm low. Each planted bug moves the measure it should.
- You checked by hand, on a few presses, that the numbers match the camera and head positions frame by frame.
- `tools\lab\run.bat` ends with every suite passing, the 47 existing ones among them, without much more time.
  `coverage.bat` and `test_lab.py` still work.

## Stop and ask

If a score needs a change to the mod or the recorder, or if older commits can't be built without one.

## Report

`docs/reviews/lab-scores-impl.md`: a short plain-English summary first, then how to run it, what each score means, the
baseline, what the scores can't tell, decisions you took, and a self-check (what you verified and how, what is untested,
files touched). Set stage 6's status in the roadmap. Small commits, plain messages, no AI attribution or trailers,
signing on, pushed, clean tree. Finish with a few lines the user can read on a phone.
