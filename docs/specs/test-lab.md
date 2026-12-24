# Spec: automated test lab

Status: approved by the user 2026-12-24.

## Intent

One command that says whether the mod still works, without launching the game. It should make later iteration safer,
and be a substantial engineering piece in its own right.

## Today

Each feature has its own test program in `tools/`, run by hand, with its own arguments and no shared pass or fail.
`tools/perf` already runs the real `AimAssist.dll` against a stand-in SDK with a made-up world.

## Stages (each committed and usable alone)

1. Baseline: run every existing suite unchanged and record the results.
2. One command in `tools/lab`: builds and runs all suites, prints pass / fail / skip, writes a report, non-zero exit
   on failure.
3. Proof that it catches bugs: break temporary copies of the mod source and show the right suite fails.
4. New behaviour tests through the real DLL: aimbot and ESP scenarios (target dies, no target, failed head read,
   pause, scene change, panic key, stored gain).
5. Benchmarks: two builds compared in one run, in microseconds per frame.

## Not goals

No mod or SDK source changes, no booting or emulating the game, no cloud CI (the exe can't leave this PC).

## Done

The user runs one command and reads one table. A deliberately planted bug turns it red. A green run does not replace
the in-game test.
