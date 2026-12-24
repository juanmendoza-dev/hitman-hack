# Test lab: implementation notes

Spec: `docs/specs/test-lab.md`.

## Summary

- **What it does:** run `tools\lab\run.bat` in a terminal (a double-click closes the window at the end). After about 90 seconds it
  says whether the mod still passes its tests, without the game.
- **What passes:** everything, on the current menu build (`2578b493`): 38 tests and a speed comparison.
- **What fails:** nothing. No bug was found in the mod. Two of the older tests sometimes failed on a busy PC for no reason; both
  are fixed.
- **Does it notice bugs?** 51 bugs were put into copies of the mod, one at a time. All 51 were noticed.
- **Speed:** the new menu build costs the same per frame as the build in the game folder. The menu itself was closed.
- **What it can't check:** the real game. The people, camera and mouse are made up, so a wrong idea of how the game behaves is
  wrong in the test too. It also can't judge how things look or feel. Green means "worth trying in the game", not "works".

## Running it

`tools\lab\run.bat` builds the mod and every test program, runs them and prints one table. About 90 s. Exit code 0 all passed,
1 something failed, 2 nothing failed but something couldn't run. Report and logs: `tools/lab/out/run` (ignored by git).
`--only recoil menu` runs some suites, `--base <commit>` picks what the benchmark compares with, `--sdk` and `--exe` point at another worktree or exe copy.

- The mod's source is copied once per run, and the DLL, the stand-in and every test are built from that copy. The worktree's
  own `_build` is only read, for its libraries and compiler flags.
- A pass needs exit code 0, no failed check, the program's own last line, and at least the number of checks it is known to make.
  A crash, a hang (60 s) or a build error is a FAIL. A missing or different exe, or an SDK that was never built, is a SKIP.
- The pattern check's report is read, not its exit code. The four known patterns are listed in `suites.py`; anything else fails.

## Result, 2026-12-24

`menu` `2578b493`, tests at `e701b5ac`: ALL 39 PASSED, exit code 0, 90 s.

| Suite | Result | Checks |
|---|---|---|
| headbone (reading the head and skeleton) | pass | 318 |
| spin-pose, spin-hook | pass | 68, 43 |
| spin create: late, early, early-fails, inner-fails, reload, bad-pattern, wrong-build | pass | 5, 5, 3, 3, 4, 2, 1 |
| recoil | pass | 63 |
| tracers | pass | 9 |
| menu | pass | 126703 |
| patterns | pass, 4 known exceptions | 267 |
| dll-faults (memory that vanishes while it is read) | pass | 1 |
| 23 scenes, aimbot and ESP | pass | 2 to 10 each, 128 in all |
| benchmark | pass, no warning | 14 timings |

## Planted bugs

`python -I tools\lab\planted.py` puts one bug at a time into a copy of the mod's source and runs the suites that contain that
file. About 4 minutes. The untouched source has to pass first, a bug that doesn't compile doesn't count, and the bug's text has
to be in the file exactly once.

Before the scenes existed, 18 of 20 were caught: a flipped aim angle and dead NPCs not being skipped went unnoticed. Now it is
51 of 51, and every scene has been turned red by at least one.

| Planted bug | File | Turned red |
|---|---|---|
| null check on an NPC's bone data dropped | BoneRead.cpp | headbone |
| bone count read at the wrong offset | BoneRead.cpp | headbone, dll-faults, 21 of 23 scenes |
| pose read while the game is writing it | BoneRead.cpp | headbone |
| memory that vanishes during a skeleton read isn't caught | BoneRead.cpp | dll-faults |
| old skeletons never dropped | SkeletonEsp.cpp | headbone, scene skeletons |
| a sign flipped in the turned rotation | SpinPose.h | spin-pose, spin-hook |
| a looped bone table never ends | SpinPose.h | spin-pose |
| 47's body read at the wrong offset | Spin.cpp | spin-hook |
| hooks created on the first tick, not at mod load (the MinHook failure of 2026-12-21) | Spin.cpp | spin-early, spin-inner-fails |
| the box stays locked after a MinHook failure | Spin.cpp | spin-late, spin-early-fails |
| the first hook stays when the second fails | Spin.cpp | spin-inner-fails |
| only the first pattern has to be found | Spin.cpp | spin-bad-pattern |
| the box works on an unknown game build | Spin.cpp | spin-wrong-build |
| hooks stay on when the mod unloads | Spin.cpp | spin-hook, spin-reload |
| the kick goes down instead of up | RecoilMath.h | recoil |
| a click held back fires after the lock ends | RecoilMath.h | recoil |
| bullet direction hooked at the wrong address | Recoil.cpp | recoil |
| a shot can read half of a new head and half of the old one | Recoil.cpp | recoil |
| tracers to NPCs behind the camera go to the top | TracerMath.h | tracers, scene tracers |
| the range slider changes the FOV | Menu.cpp | menu |
| sign flipped in the aim angle | AimAssist.cpp | 19 of 23 scenes |
| dead NPCs not skipped | AimAssist.cpp | 6 of 23 scenes |
| the lock stays on a dead target | AimAssist.cpp | scenes target-dies, target-dies-no-switch |
| the last turn stays published after a kill | AimAssist.cpp | scene target-dies |
| auto switch off is ignored | AimAssist.cpp | scene target-dies-no-switch |
| the squared distance is compared with the plain range | AimAssist.cpp | dll-faults, 23 of 23 scenes |
| the FOV is taken as the half angle twice over | AimAssist.cpp | scene no-target |
| the aimbot's range setting isn't used | AimAssist.cpp | scene no-target |
| a turn expires before the next frame at 30 fps | AimAssist.cpp | scene frame-rates |
| aims behind a moving target, not ahead | AimAssist.cpp | scene moving-target |
| a hard lock adds the user's mouse to its turn | AimAssist.cpp | scene hand-on-mouse |
| letting go of the button doesn't end the press | AimAssist.cpp | 5 of 23 scenes |
| the lock goes on after a pause | AimAssist.cpp | scene pause |
| a published turn never expires | AimAssist.cpp | scene pause |
| closing the menu with the button held counts as a press | AimAssist.cpp | scene menu-opens |
| a scene change doesn't end the lock | AimAssist.cpp | scene level-change |
| the panic key stops the lock but leaves the aimbot on | AimAssist.cpp | scene panic-key |
| null check on the camera dropped | AimAssist.cpp | scene no-camera |
| null check on the player dropped | AimAssist.cpp | scene no-camera |
| aims at the feet when the head can't be read | AimAssist.cpp | scene head-read-fails |
| one failed head read moves the aim at once | AimAssist.cpp | scene head-read-fails |
| the aim jumps between head and fallback | AimAssist.cpp | scene head-read-fails |
| the measured gain is never written | AimAssist.cpp | scenes first-press, stored-gain-wrong, stored-gain-old-build, stored-gain-garbage |
| the stored gain's look names are swapped, so it's never used | AimAssist.cpp | scenes stored-gain, stored-gain-wrong, scope-zoom |
| a gain from another game build is used | AimAssist.cpp | scene stored-gain-old-build |
| the bounds check lets NaN through | AimAssist.cpp | scene stored-gain-garbage |
| turning the wrong way isn't noticed | AimAssist.cpp | scene stored-gain-wrong |
| a gain measured at another zoom is used | AimAssist.cpp | scene scope-zoom |
| boxes are 1.08 m high, not 1.8 | AimAssist.cpp | scenes no-camera, boxes, esp-pause |
| boxes stay on a loading screen | AimAssist.cpp | scene esp-pause |
| a skeleton line starts at the wrong arm | AimAssist.cpp | scene skeletons |

- `patterns` has no planted bug, because it reads the SDK and the exe, not the mod. `test_lab.py` checks that a new miss fails.
- Some scenes were too easy at first, and bugs in their own subject got past them: one failed head read moving the aim, and a tracer
  to someone behind and above. A cone twice as wide would have too, by the angles (not run). All three scenes are stricter now.
- Two bugs were replaced because they changed nothing you could notice: a flag that only picks a text, and one of the mod's two
  range checks. The range is broken where the setting is read instead, which gets past both.

## Scenarios

`tools/lab/scenarios.cpp`: 23 small scenes played through the real `AimAssist.dll`, each in its own process. The NPCs, the
camera and the ini are made up; the camera turns by the numbers in `docs/logs/2026-12-16-nudge-test-ZHMModLoader.log` (0.06445 and
0.05816 degrees per unit, seen two frames later). The checks look at where the crosshair ends up, what input the game gets,
which lines are drawn and what is in the ini. The DLL runs on a fake clock, so a run is the same every time and takes no time.

## Benchmark

`tools/lab/benchmark.py`, also the last row of `run.bat`: a commit (the build in the game folder, `ff79c34d`, unless `--base` says
otherwise) against the worktree, in microseconds per frame with 300 NPCs. Both are built the same way in the same run, each
with the stand-in SDK made from its own source, so a DLL can't be measured with another commit's headers. They take turns for 5
rounds, and the base runs twice a round to show the noise. Slower than 5%, 2 us and twice the noise is a warning. Not
building, crashing, or losing the target is a FAIL.

Checked with a slowed copy (the actor type looked up by name for every NPC): 14 us more in the six scenes that use it, all six
flagged, the others quiet.

## Decisions

- **Older tests changed.** `tools/recoil` and `tools/spin` each had a threaded check that also failed when the other threads hadn't
  got a turn yet. They now wait for real work first. The recoil one failed in about 6% of loops under load and then in none of
  6400; the spin one in 12 of 60 runs and then in none of 120. In every failure looked at, the bad count was 0.
- **`tools/perf` changed:** the two fixes listed under the baseline, and its start-up code is shared with the scenes.
- **The lab's own DLL isn't byte-identical** to the one `build-aim.bat` makes. Same source and flags, other file paths.
- **The benchmark warns from 2 us.** At 0.5 us it warned about differences that came and went between runs.
- **At most three compilers at once.** Without the limit the planted bug run left 1 GB of memory free, and an earlier run was
  stopped for it. With it at least 9 GB stayed free (12 GB in `run.bat`), and it takes as long.
- **Two lab runs at once don't work:** they share `tools/lab/out/run`, which is emptied at every start.

## No compiler found, 2026-12-24

At 16:07 a run from the user's PowerShell window skipped all 38 suites with "no Visual Studio compiler". A run from a new window
at 16:12 passed, before anything was fixed.

- **The flaw:** Visual Studio's setup script (`vcvars64.bat`) got everything the terminal had set. Three leftovers each made the lab
  miss the compiler:

| In the terminal | What happened |
|---|---|
| both a `PATH` and a `Path`, in that order | setup worked, but the lab read the old one; about 1.5 s |
| a PATH of about 7000 to 8100 characters | "The input line is too long", exit 255; 0.1 to 0.8 s |
| `VSINSTALLDIR` pointing to a wrong folder | exit 1; 1.1 s |

- **Which one it was at 16:07 isn't known.** Nobody recorded what that window had set. The doubled PATH fits best: that run spent
  about 1.6 s in the setup.
- **The fix:** the script gets only what Windows itself sets, and a short PATH. Same `cl.exe`, `INCLUDE` and `LIB` as before.
- **Checked:** ALL 39 PASSED with all three leftovers set at once. `test_lab.py` covers the long PATH and `VSINSTALLDIR`; the doubled
  PATH was checked by hand, because Python merges the two names when it starts a program.
- When nothing can run, the console now says why.

## Mod bugs found

None. The mod behaved as its specs say in every scene.

## Self-check

- **Null checks and loop bounds:** the scenes check a line count before reading a line, and stop at the drawn count. An unknown
  scene name, a DLL that doesn't load or a clock that can't be replaced fails the run. The two waiting loops in the recoil and spin
  tests end when the work is done; if it never is, the lab stops them after 60 s and calls it a FAIL.
- **Files within scope:** only `tools/`, `docs/`, `.gitignore` and `PROJECT.md`. The mod's worktree is clean and still on `menu`.
  Nothing was installed and the game wasn't started.
- **No game files committed:** only source and text files. Builds, logs and copies are in `tools/lab/out`, ignored by git.
- **Not reviewed by anyone else,** as agreed for this task.
- **Untested:**
  - Recoil control together with the aimbot. Recoil runs on the game's own code in its own test, but no scene has a gun firing.
  - Spin and look down inside the DLL, and the menu's buttons changing real settings.
  - Real mouse handling, other sensitivities, controllers, and other game builds.
  - The real SDK: it is a stand-in here, so its drawing and settings file aren't tested.

## Baseline, 2026-12-24

Every existing program in `tools/`, unchanged, against `menu` `2578b493` and the 3.300.1.0 exe copy (hash checked). `build-aim.bat`
says `BUILD OK`; `AimAssist.dll` was already up to date (SHA-256 4f5cda6e...).

| Program | Result | Checks |
|---|---|---|
| headbone | pass | 318 |
| spin, pose | pass | 68 |
| spin, hooks | pass | 43 |
| spin, seven create scenarios | pass | 5, 5, 3, 3, 4, 2, 1 |
| recoil | pass | 63 |
| tracers | pass | 9 |
| menu `--test` | pass | 126703 |
| pattern check | exits 0 whatever it finds | 267 patterns: 263 unique, 3 ambiguous, 1 missing |
| perf bench | **didn't start** (error 127) | none |
| perf bench, `faults` | **didn't start** (error 127) | none |
| spin bench, empty UI submit | run, timings only | the spin tests again, with the shipped flags |

- **Pattern check:** missing is `ZWorldInventory_DestroyItem`; ambiguous are `ActiveGrid`, `BoolConditionListenerManager` and
  `AgentsStore` (2 matches each). The same four as in `docs/version-check.md`. The mod uses none of them.
- **Perf bench:** the stand-in SDK hadn't kept up with the recoil build. It lacked the `RecoilWeapon` hook the mod imports, and
  the bench process was too small for the addresses `Recoil.cpp` compares. Both fixed in `tools/perf`; it runs again (aimbot
  ends on the head, 21 faults caught in `faults` mode).
