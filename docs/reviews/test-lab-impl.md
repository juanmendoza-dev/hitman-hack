# Test lab: implementation notes

Spec: `docs/specs/test-lab.md`.

## Running it

`tools\lab\run.bat` builds the mod and every test program, runs them and prints one table. About 90 s. Exit code 0 all passed,
1 something failed, 2 nothing failed but something couldn't run. Report and logs: `tools/lab/out/run` (ignored by git).
`--only recoil menu` runs some suites, `--base <commit>` picks what the benchmark compares with, `--sdk` and `--exe` point at another worktree or exe copy.

- The mod's source is copied once per run, and the DLL, the stand-in and every test are built from that copy. The worktree's
  own `_build` is only read, for its libraries and compiler flags.
- A pass needs exit code 0, no failed check, the program's own last line, and at least the number of checks it is known to make.
  A crash, a hang (60 s) or a build error is a FAIL. A missing or different exe, or an SDK that was never built, is a SKIP.
- The pattern check's report is read, not its exit code. The four known patterns are listed in `suites.py`; anything else fails.

## Planted bugs

`python -I tools\lab\planted.py` puts one bug at a time into a copy of the mod's source and runs the suites that contain that
file. The untouched source has to pass first, a bug that doesn't compile doesn't count, and the bug's text has to be in the
file exactly once.

Before the scenarios, 18 of 20 were caught. Missed: the aim angle's sign flipped, and dead NPCs not skipped. No suite looked at
what the aimbot or the boxes do.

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
