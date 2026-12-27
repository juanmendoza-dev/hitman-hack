# Test lab coverage: implementation notes

Task: `docs/handoff-prompts/agent-1-lab-coverage.md`. Stage 1 of `docs/specs/test-lab-roadmap.md`.

## Summary

- **The command:** `tools\lab\coverage.bat`, about 70 seconds. The report is `tools/lab/out/coverage/report.md`: a table per file, then the lines
  no test runs, by function, with the code. It needs nothing installed.
- **AimAssist, 4951 lines of code:**

| | Lines | |
|---|---|---|
| Run inside the real `AimAssist.dll` | 2366 | 48% |
| Partly run there (one side of a condition, for example) | 86 | 2% |
| Run only in a test program, never in the DLL | 1273 | 26% |
| Never run by any test | 1226 | 25% |

- **Recorder, 997 lines of its own:** 916 run in `Recorder.dll`, 32 partly, 15 only in its test program, 34 never.
- **Biggest gaps:** no test ever fires a shot while the aimbot is on. Of the 27 places where the aimbot stops or lets go of a
  target, 19 have never run. Spin, look down and the recoil hooks never run inside the DLL. The window you see in the game is never drawn.
- **About 480 of the 1226 never-run lines can't run in the game either:** old test tools with no switch left to turn them on.
- **Can it be trusted?** In the mod's own tests a debugger found no line called run that wasn't. There is one known blind spot: after a crash
  that is caught, the lines right behind it can show as run. That happened in a small trial program (see "What it can't tell").
- No mod bug was found. Nothing was looked for beyond what runs.

## Gaps worth testing, ranked

This is the input for stage 2. Line numbers are at `0a38f6a`.

| # | Gap | Where | Why it matters | Effort |
|---|---|---|---|---|
| 1 | **Shooting with the aimbot on.** The shoot key is never held in a scene, and the weapon hook never runs in the DLL | `AimAssist.cpp` 3073-3077, 4175-4179, 4370-4371, partly 3094, 3100, 3134, 4020; `OnRecoilWeapon` 2691-2698; `Recoil.cpp`, `RecoilMath.h` | It is how the aimbot is always used. The rules that keep the lock through a kick have never been run | The key: one scene. The weapon hook: more, see 4 |
| 2 | **The aimbot's emergency stops** | camera jumped or far away 4079-4120, input not consumed 4423, gain wrong 4429, turning away 4466, shaking 4480, target jumped, out of range, too close, left the cone 4246-4299, limits per press 4021-4038 | They stop the view from running away when something is wrong. If one is broken, nobody notices until it is needed | Small scenes, about one per stop |
| 3 | **A crash while reading a head** | `BoneRead.cpp` 789-790 | The guard for the aimbot's own head read has never caught anything. `dll-faults` only gets into the skeleton's guard. Without it the game crashes | One scene like `dll-faults`, skeletons off |
| 4 | **Spin, look down and recoil inside the DLL** | `Spin.cpp` 239 lines, all 165 of `SpinPose.h`, `Recoil.cpp` 165, `RecoilMath.h` 72: only in test programs | Each part is tested alone. That the DLL connects them, and that they work together with the aimbot, isn't | Large: the stand-in game needs the exe's code in it |
| 5 | **The window in the game** | `Ui.cpp` 208, `DrawAimbotControls` 4879-4937, `DrawEspControls` 2198-2234, `DrawSkeletonControls` 2435-2472, the tick boxes in `Spin.cpp` | A slider connected to the wrong setting would go unnoticed, and so would settings that aren't saved | Medium, but see the note |
| 6 | **Damaged settings** | `ParseStoredGain` 378-405, `ParseStoredURef` 434-460, `LoadStoredURef` 4770-4796, `KeepMeasuredGain` 4664-4692 | A half-written or old ini. One kind of damage is tested, about ten aren't | Small |
| 7 | **Crowds and broken lists** | tracers over the limit 2013-2017, `CollectActors` 1565-1596, `ReadCameraPose` 745-766 | Big crowds and level changes are where null pointers turn up | Small. Stage 4 would reach most of it |
| 8 | **Hook failures** | `Spin.cpp` 402-424, 466-469, 496-502; `Recoil.cpp` 338-352, 382-396 | What happens when switching a hook on fails halfway | Small, `spin_create` has the tools for it |
| 9 | **Recorder** | 34 lines: two NPCs too close to mark, disk full, another game build | Little left | Small |

- **Note on 5:** the lab's 126703 menu checks are all on the new menu (`Menu.cpp`), which isn't connected to the mod yet. Not one of its lines runs in the
  DLL. The old window is the one the game shows. Decide first which one stays, then test that one.
- **Not worth a test:** the nudge test (about 235 lines), the probe window (about 210) and the actor type check (35). Nothing in the source
  can switch them on. Deleting them would be a mod change, so it's a question for the user. The timing log (about 65) only runs with `timing = true`.

## Shown to be right

| Check | Result |
|---|---|
| A small program with known answers (`tools/lab/known`), measured like the mod: 30 marked lines, with crashes, lambdas, templates and half-run conditions | every marked line right. Runs with `test_lab.py`. **Not right:** the lines behind a caught crash, two of them in the first version, were shown as run. The program still has one, with a comment |
| A second, independent method: a debugger with a breakpoint on every line of the mod, all programs but the recorder's file test | no line called run that wasn't reached. The other way: one line, which depends on timing (see below). Three lines called partly run weren't reached, all closing braces of functions that return early (`AimAssist.cpp` 2155 and 2542, `Spin.cpp` 697) |
| Crashes planted on 1760 of the 2499 lines the DLL "never" runs (the others can't take one), all in one normal build | 23 of 24 DLL suites stay green. `dll-faults` hit one, `BoneRead.cpp:407`, which depends on timing (see below). Without that one: all 24 green |
| A crash planted on one of five lines the DLL "runs" | red every time |
| `scene-level-change` left out | its 8 lines, `OnClearScene` among them, go from run to never run. Four lines of the bone reader changed too, see below |
| The report's own code broken in 8 ways | its tests turned red every time |
| Every line the compiler made code for | is in the measurement, except five in `AimAssist.dll` and two each in `Recorder.dll` and `headbone`. All are closing braces or the end of the file. The recorder's file test wasn't compared |

The debugger and the crash scripts were for this check only and aren't in the repo.

## What it can't tell

- **A line that ran wasn't necessarily checked.** A test can run a line and not notice that its result is wrong. That is stage 5.
- **Blind spot: after a crash that is caught, the lines right behind it can show as run,** up to the next call or condition. Only for a bad memory
  read in the mod's own line. In today's tests that happens in two places (`Spin.cpp:134`, `SpinPose.h:175`), and what follows them does run in other checks. A new test that crashes on purpose needs a look.
- **It isn't the shipped build.** The compiler's optimising is off, or lines would get mixed up. The plain lab tests the optimised one.
- **A template line counts as run if any version of it ran.** 18 lines have a version that didn't.
- **Functions nothing calls** have no code, so they are in no number. The report lists them by name: one in each mod, both used only while compiling.

## Suites that behave differently under coverage

- None fail. All 39 measured suites pass with the same number of checks.
- **Two lines changed between two full runs** (`BoneRead.cpp` 129 and 407), out of 9402. They depend on when memory vanishes in `dll-faults`. Leaving out
  one scene moved two more nearby (`BoneRead.cpp:938`, `BoneRead.h:119`). So a change of a line or two in the bone reader means nothing.
- If a suite fails, it is named at the top of the report, its data is left out, and it is run again without coverage to say whether only coverage breaks it.
  Tried with a time limit that was too short.

## Decisions

- **Separate command** (`coverage.bat`, `coverage.py`, `coverage_report.py`). `lab.py`, `build.py`, `suites.py`, `planted.py` and `benchmark.py` are unchanged.
- **Counters are put into the programs before they run.** Microsoft's tool can also do it while they run, but that silently left out 62 lines and
  crashed `spin-hook`.
- **"Partly" is its own column** and never counts as run. A line shared with a lambda that never ran is partly run.
- **The stand-in game isn't measured,** although it has `BoneRead.cpp` and `SkeletonEsp.cpp` in it. It only uses them to build its made-up NPCs.
- **`BoneRead.cpp` in `Recorder.dll`** is in the recorder's table only.
- **Not measured:** `patterns` (runs none of the mod's code) and the benchmark.
- **`--only`** measures some suites. The report then says INCOMPLETE and names what is missing.
- The output folder takes about 830 MB. It is ignored by git and emptied at every start.

## Self-check

- **Files within scope:** new files in `tools/lab`, one line in `tools/lab/test_lab.py`, this file and the roadmap. Nothing under `Mods/`, `sdk/` or in the SDK clone.
- **No game files or build output committed.** Nothing was installed or downloaded, and the game wasn't started.
- **At the end:** `run.bat` says `ALL 41 PASSED` (run from the worktree, which works), `test_lab.py` passes with 46 tests, 3 of 3 sample planted bugs are caught.
- **Untested:** the full `planted.py` run (only the sample). Another Visual Studio version or edition: the tool's path is fixed in `coverage.py`.
  The recorder's file test wasn't checked with the debugger, because it starts its program many times.

## For PROJECT.md

> 2026-12-26: lab coverage built (stage 1, notes `docs/reviews/test-lab-coverage-impl.md`). `tools\lab\coverage.bat` shows in about 70 s which lines of the mod
> no test runs. AimAssist: 48% run in the real DLL, 26% only in a test program, 25% never. Biggest gaps: shooting with the aimbot on, the aimbot's
> emergency stops, spin, look down and recoil in the DLL, and the in-game window. The new menu is tested but still not connected. Open question for the user:
> delete the old nudge test, probe window and actor type check (about 480 lines nothing can switch on)? Next: stage 2.
