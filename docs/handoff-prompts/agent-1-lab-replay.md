# Agent 1: replay recordings in the test lab

## Role

You are the implementer for Hitman Hacks, a single-player, offline-only mod for HITMAN World of Assassination, built as
an internal DLL on ZHMModSDK. The user doesn't write C++. Make the test lab play back real recordings of the game, so
the real `AimAssist.dll` runs on real NPC, camera and mouse data instead of a made-up world. The next feature, chams,
has to be proven this way before the user tries it in the game.

Ground rules, never break them:

1. Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
   anything that talks to the game's servers.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. Never install into the game folder, never launch the game.
4. Never push to the upstream ZHMModSDK remote.

## The user may be away

Take the sensible default on small things and note it in the report. Stop and ask only for an install or download, or a
change to the scope below. This task is approved: skip brainstorming and plan approval.

## Work in your own worktree

From `C:\Users\superCookie\Desktop\hitman hacks` run `gwt new replay`, work and run the lab there, and
`gwt land replay` when done. Don't edit `PROJECT.md`: put the entry you would have added at the end of your report.

## Read first

- `docs/specs/test-lab-roadmap.md` (this is the second half of stage 9), `docs/reviews/lab-record-impl.md`,
  `docs/reviews/test-lab-impl.md`, `PROJECT.md` "Where the code lives" and entries 69 to 72.
- `tools/lab/recording.py` (the reader) and `Mods/Recorder/Src/RecordFormat.h` (the format, read only). If something
  other than `recording.py` parses a clip, check its numbers against that reader.
- `tools/lab/scenarios.cpp`, `tools/perf/stand_in_sdk.cpp`, `tools/lab/build.py`, `suites.py`, `coverage.py`.

## The clips

In `C:\Users\superCookie\projects\hitman-aim\recordings`, made 2026-12-27 with AimAssist's features off:

| File (`2026-12-27_...`) | What |
|---|---|
| `00-08-21-338.hmrec` | 80 s, 56 MB, 13 marks |
| `00-11-16-020.hmrec` | 167 s, 114 MB, 28 marks, pauses, 5 dead NPCs |
| `00-19-13-509.hmrec` | 48 s, 27 MB, 6 marks, a mission restart (2 scenes) |

**Never commit a clip or a piece of one.** The repo is public, and GitHub refuses files over 100 MB. Without the clips,
their suites report SKIP. A small made-up clip, written by the recorder's real writer, keeps the replay code itself
tested everywhere.

## Checked, and not checked

Checked 2026-12-27:
- `AimAssist.cpp` calls `std::chrono::steady_clock::now()` directly, with limits from 50 ms to 60 s. A replay that runs
  on the real clock won't give the same result twice. It needs control of the DLL's clock.
- Mouse against camera in all three clips: correlation -1.00, -0.0688 deg per unit at vertical FOV 40, 1 frame later.
  The mod's stored gain is -0.0430 at FOV 25, which fits a gain proportional to FOV. Other FOVs are in clip 2.
- Skeletons: about half are `not read (over 16 bone reads this frame)`. Rays: roughly 1 NPC frame in 12 to 20 is tested.
- In clip 3, `implausible offset` is 3,664 head reads, all in the second scene (after the restart), on 4 NPCs.

Not checked:
- How the scenes fake the clock, keys, camera and bone memory today, and what has to change to feed them a clip.
- Whether the recorded joints are enough to build bone memory the mod's reader accepts.

## The task

In this order.

1. **Fixed camera.** Play back the recorded camera, 47, NPCs, skeletons, frame times, pauses and the scene clear into
   the real DLL. This covers ESP, skeletons and head reads.
2. **Steered camera.** NPCs still come from the clip, but the mouse output of the mod turns the camera. Without this the
   aimbot can't be tested, because a recorded camera ignores it. Show first that feeding the recorded mouse into your
   camera model reproduces the recorded camera, and say how far it drifts. The camera also moves when it turns around
   47: say how you handle that.
3. **Gaps stay gaps.** Held or interpolated values are labelled. A failed read replays as a failure. "Not tested" never
   becomes "visible". Make the recorded ray results available for chams later, but write no visibility rule.
4. **One command** that replays a clip and prints a short plain summary of what the mod did.
5. **Lab suites** in `run.bat`, on short excerpts by default, with an option for whole clips.
6. **The 4 NPCs** with `implausible offset`: say what the recording shows about them, and whether the mod would
   mishandle them. Report only.

## About the marks

Count a mark as the truth only if it is `ok` and under 3 degrees off. Don't assume the rays agree with them: some
`visible` marks at about 45 m read blocked on every layer, and one at 9 m reaches 3 of 7 joints. List these as open
questions. Don't tune the replay to make them agree.

## Constraints

- Change `tools/`, `docs/` and `.gitignore` only. No edits under `Mods/`, `sdk/` or in the SDK clone. If the mod has to
  change for replay to work, stop and ask.
- No installing, no downloads. Never run two lab runs at once.
- Not in this task: chams, aim scores, scene pictures.

## Done

- The same clip gives the same result twice. An empty replay would too, so also:
- What the mod reads (heads, joints, NPC count, camera) matches the clip within a tolerance you state.
- Planted bugs turn it red: a shift of one frame, swapped NPCs, a wrong gain, a dropped scene clear.
- `tools\lab\run.bat` ends with every suite passing, all 41 old ones among them, and without much more time.
- `tools\lab\coverage.bat` and `test_lab.py` still work.

## Report

`docs/reviews/lab-replay-impl.md`: a short plain-English summary first, then how to run it, what a replay can't tell
(NPCs don't react to 47; NPCs in range but not recorded are missing, up to 238 a frame, so timings are not game
performance), decisions you took, and a self-check. Set stage 9's status in the roadmap. Small commits, plain messages,
no AI attribution or trailers, signing on, pushed, clean tree. Finish with a few lines the user can read on a phone.
