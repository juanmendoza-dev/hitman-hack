# Agent 1: test lab coverage report

## Role

You are the implementer for Hitman Hacks, a single-player, offline-only mod for HITMAN World of Assassination, built as
an internal DLL on ZHMModSDK. The user doesn't write C++. Add a coverage report to the test lab: which lines of the mod
does no test ever run? Its gap list decides what gets tested next, so a report that wrongly says "covered" is the worst
outcome.

Ground rules, never break them:

1. Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
   anything that talks to the game's servers.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. Never install into the game folder. The user asks Agent 0 for that.
4. Never push to the upstream ZHMModSDK remote (`origin` in the SDK clone).

## Work in your own worktree

Another session is committing to this repo at the same time. From `C:\Users\superCookie\Desktop\hitman hacks` run
`gwt new coverage`, work and run the lab there, and `gwt land coverage` when done. Don't edit `PROJECT.md`: put the
entry you would have added at the end of your report.

## The user may be away

Don't wait for answers on small things: take the sensible default and note it in the report. Stop and ask only for an
install or download, or a change to the scope below. This task is approved: skip brainstorming and plan approval.

## Read first

- `docs/specs/test-lab-roadmap.md` (this is stage 1), `docs/reviews/test-lab-impl.md`,
  `docs/reviews/lab-record-impl.md` ("Lab"), and `PROJECT.md`, "Where the code lives".
- `tools/lab/build.py`, `lab.py`, `suites.py`.

## Environment

- Lab: `tools/lab`, run it with `tools\lab\run.bat` (about 100 s, 41 suites). It takes the mod source from the
  checkout it sits in. It has not been tried from a worktree.
- Mod source, read only for you: `Mods/AimAssist` and `Mods/Recorder` in this repo.
- SDK clone, read only: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`, branch `hitman-hack`.
- Exe copy: `C:\Users\superCookie\projects\hitman-aim\re-work\HITMAN3.exe` (the lab checks its hash).
- Visual Studio 2026 Community, `C:\Program Files\Microsoft Visual Studio\18\Community`.

## Checked

- 2026-12-26: all 41 suites pass at `af5d749`.
- 2026-12-26: in `tools/lab/build.py`, `TEST_FLAGS` has no `/Zi`. The stand-in `ZHMModSDK.dll` has it. Check what the
  other builds pass: without it there is probably no line data.
- 2026-12-25: `C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\Extensions\Microsoft\CodeCoverage.Console\Microsoft.CodeCoverage.Console.exe`
  exists. `OpenCppCoverage` and `dotnet-coverage` are not on PATH.
- 2026-12-25: `BoneRead.cpp` and `SkeletonEsp.cpp` are compiled into the stand-in `ZHMModSDK.dll` as well as
  `AimAssist.dll`.

## The task

1. **Spike first.** Measure one scene and one standalone test. If the console tool can't do it, report what else could,
   with what each needs, and stop. Don't install anything without asking.
2. **Opt-in coverage mode** with its own build flags and its own output folder. The plain `run.bat`, the benchmark and
   `planted.py` behave as before. The benchmark is not measured.
3. **Merge by source file**, over the mod's own source only (no SDK, ImGui, stand-in or test code). Keep two numbers
   apart: run inside the real `AimAssist.dll`, and run only in a test program. `Recorder.dll` gets its own table,
   never added into the AimAssist numbers. One merged figure would hide that spin and
   look down never run inside the DLL.
4. **Report:** a per-file table, then the unexecuted line ranges, grouped by function where possible. Readable without
   opening any other tool.
5. A suite that fails only under coverage is listed by name in the report. Never drop it silently, and never count its
   file as measured if it gave no data.

## Constraints

- Change `tools/`, `docs/` and `.gitignore` only. No edits under `Mods/`, `sdk/` or in the SDK clone.
- No installing, no downloads, no launching the game.
- Never run two lab runs at once: they share `tools/lab/out/run`.
- Don't write the tests for the gaps you find. That is stage 2.

## Done

- One command produces the report.
- Shown to be right: a line known to run shows as covered; a line known not to run shows as uncovered; leaving out the
  only scene that reaches some line flips that line.
- Plain `run.bat` ends with `ALL 41 PASSED` (more if you added suites), and `test_lab.py` passes.

## Report

`docs/reviews/test-lab-coverage-impl.md`:

- A short plain-English summary first: the command, the numbers, the biggest gaps.
- The gaps worth testing, ranked, with why each matters. This is the input for stage 2.
- What coverage can't tell: a line that ran wasn't necessarily checked.
- Decisions you took, and suites that behave differently under coverage.
- **Self-check:** files within scope, no game files or build output committed, what is untested.

Set stage 1's status in the roadmap. Small commits, human messages, no AI attribution or
trailers, signing on, clean tree, pushed. Finish with a few lines the user can read on a phone.

Offline only, never install into the game folder, never edit mod source in this task.
