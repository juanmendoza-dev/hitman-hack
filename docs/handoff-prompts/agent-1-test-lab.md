# Agent 1: automated test lab

## Role

You are the implementer for Hitman Hacks, a single-player, offline-only mod for HITMAN World of Assassination, built as
an internal DLL on ZHMModSDK. The user doesn't write C++. Build the off-game test lab in `docs/specs/test-lab.md`.
It is what future changes will be checked against, so a suite that passes without checking anything is the worst
outcome.

Ground rules, never break them:

1. Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
   anything that talks to the game's servers.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. Never install into the game folder. The user asks Agent 0 for that.
4. Never push to the upstream ZHMModSDK remote (`origin` in the SDK clone).

## The user is away

They left this running. Don't wait for answers: take the sensible default, note it in the report and keep going. If
one stage is blocked, finish the others. Only the ground rules are a reason to stop.

The spec is approved. Skip brainstorming, design approval and plan approval, and don't ask how to execute or finish.
Start with stage 1. You may delete files and folders you created yourself in the lab's ignored output folder or in temp.
Nothing else.

## Read first

- `docs/specs/test-lab.md` and `PROJECT.md` (latest entries) in `C:\Users\superCookie\Desktop\hitman hacks`.
- `tools/`: every build script and test source. Start with `tools/perf/stand_in_sdk.cpp` and `host.cpp`,
  `tools/spin/game_image.h` and `tools/verify_patterns.py`.

## Environment

- Notes repo (the lab goes here, in `tools/lab`): `C:\Users\superCookie\Desktop\hitman hacks`, branch `main`.
- Mod source: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone`, on branch `menu` (`2578b493`). Don't
  switch branches. The build installed in the game is `recoil` (`ff79c34d`), which `menu` is built on.
- Exe copy for tests: `C:\Users\superCookie\projects\hitman-aim\re-work\HITMAN3.exe`, 3.300.1.0, SHA-256
  `2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F`. Check the hash before using it.
- Build the mod: `build-aim.bat` in the worktree with `RUSTUP_TOOLCHAIN=nightly`. MSVC is under
  `C:\Program Files\Microsoft Visual Studio\18\Community`. About 26 GB free on C:.

## Checked and not checked

- Read in the source: `stand_in_sdk.cpp` builds a fake `ZHMModSDK.dll`, loads the real `AimAssist.dll`, fakes NPCs,
  mouse input and the aim button, and reads the aimbot's state by including `AimAssist.h` with `private` redefined.
- Not checked: that any existing suite passes today, that the stand-in still builds against `menu`, that a current
  `AimAssist.dll` is in `_build`, and how far the stand-in's camera can carry new scenarios. Find out in stage 1 and
  don't assume.

## The task

Do the five stages of the spec in order, each committed and pushed before the next. Points to watch:

- **Arguments differ per suite**, and `tools/tracers/run.bat` hard-codes the worktree. The runner takes the SDK
  worktree and the exe copy as parameters, with the paths above as defaults.
- Suites to cover: spin (pose, hook, all seven create scenarios), recoil, headbone, tracers, menu `--test`, pattern
  check. Run each as its own process with a timeout. A crash or hang is FAIL. A missing prerequisite is SKIP, never
  PASS. The report names the commits tested.
- **Pattern check:** don't trust its exit code, read what it actually reports. `PROJECT.md` records a known miss
  (`ZWorldInventory_DestroyItem`) and three ambiguous patterns in an earlier run. Put confirmed known ones in an
  explicit list so the lab isn't always red. Any new miss fails.
- **Build output** goes in one ignored folder (add it to `.gitignore`), so the tree stays clean. The user may have
  `tools/menu-preview/out/menu_preview.exe` open: build the lab's copy elsewhere.
- **Game code:** `MapImage` copies sections and runs no entry point, so only functions needing no startup state can
  run. Don't try to boot the game. Never commit the exe or anything extracted from it.
- **DLL and header must match.** `stand_in_sdk.cpp` reads the mod's private fields through `AimAssist.h`. Build
  `AimAssist.dll` from the commit under test before any stand-in suite; never reuse what is already in `_build`. For
  benchmarks, pair each DLL with the `Src` of its own commit. If a match can't be shown, the result is FAIL or SKIP.
- **Planted bugs:** edit temporary copies of the source, never the worktree. Pick realistic ones (a dropped null
  check, a flipped sign in the aim angle, dead NPCs not skipped, a wrong offset). After stage 4, plant bugs against the
  scenario tests too, with a DLL built from a temporary copy of the source. A scenario test that no planted bug can turn
  red doesn't count as coverage.
- **Scenario tests** assert on behaviour (where the camera ends up, what is drawn, what is written), not on internal
  names where you can avoid it. The logs in `docs/logs` are real data.
- **Benchmarks:** timing noise warns, it doesn't fail.

## Constraints

- Change `tools/`, `docs/`, `.gitignore` and `PROJECT.md` only. No mod or SDK source edits. If a test finds a mod
  bug, write it up with a repro and leave it; that test stays visibly failing or listed as a known issue.
- No new dependencies, no network use beyond git push, no installing, no launching the game.
- No Agent 2 for this: it is desktop tooling and nothing ships.

## Done

- One command runs everything and returns non-zero on any failure.
- `docs/reviews/test-lab-impl.md`, starting with a short plain-English summary (what passes, what fails, what it can't
  check), then: the command, the result table, the planted bugs and which suite caught each, decisions you took, mod
  bugs found, and **self-check** (null checks and loop bounds in new test code, files within scope, no game files
  committed, what is untested).
- A `PROJECT.md` entry. Small commits, human messages, no AI attribution or trailers, signing on, clean tree, pushed.
- Finish with a few lines the user can read on a phone.

Offline only, never install into the game folder, never edit mod source in this task.
