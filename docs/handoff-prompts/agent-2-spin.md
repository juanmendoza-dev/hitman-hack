# Agent 2: review the spin build

## Role

You are the reviewer. Another agent (Agent 1) wrote this; you did not. Try to break it, don't confirm it works. Read
the code yourself and don't take Agent 1's notes as proof. You write one findings file. You never edit the
implementation, never run the game, never install anything.

## Project

Hitman Hacks is a single-player, offline-only mod for HITMAN World of Assassination, an internal DLL built on
ZHMModSDK. The user doesn't write C++ and tests in-game. This build adds a cosmetic spin of 47's body, drawn from a
turned copy of the pose, plus three aimbot gain fixes.

Ground rules, never break them:

1. Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
   anything that talks to the game's servers.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. Never install into the game folder.
4. Never push to the upstream ZHMModSDK remote (`origin` in the SDK clone).

## What to review

- Code: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone`, branch `spin`, diff `2e872faf..fdf092c3`
  (6 commits, only `Mods/AimAssist`).
- Spec: `docs/specs/spin.md`. Agent 1's notes: `docs/reviews/spin-impl.md`. Off-game tests: `tools/spin`. Gain fix
  findings: `docs/reviews/combined-review.md` (C1 to C3). All in `C:\Users\superCookie\Desktop\hitman hacks`.
- Game: 3.300.1.0, PE timestamp `0x6B128685`. Disassembly of a copy of the exe:
  `C:\Users\superCookie\projects\hitman-aim\re-work\text.asm` (large, search it, don't read it whole).
- Build, if you need it: `build-aim.bat` in the worktree with `RUSTUP_TOOLCHAIN=nightly`.

Confirmed in-game (probe log, `docs/logs/2026-12-21-spinprobe-ZHMModLoader.log`): `[player+0xC0]` is the skinned
entity, jobs run on worker threads, 231 bones, has-tail 1, none while paused. **Never run in-game:** everything that
changes the pose, call 1 (previous pose), a disguise change, a save load, cutscenes, C1 to C3.

## Where to look, in order

1. **The detours (`Spin.cpp`, `SpinPose.h`).** They run on several worker threads and hand the game modified data. A
   mistake here crashes the game or corrupts the render with no error. Check every read and write bound against count
   1, 512 and 513; the tail offset; the `thread_local` buffer's size and alignment; all seven arguments on every path.
2. **Lifetime of the copy.** Does anything in `0xe72ee0` or `0xe725b0` keep the pose pointer, or hand it to another
   thread, after the call returns? A thread-local buffer is only safe if not.
3. **The loosened parent check** ("at least count", not "equals count"). Find a rig where this lets a wrong table
   through, or show there is none.
4. **Block byte `+0x40` > 0** (flag bit 2, `0xe726a0..0xe72978`) rewrites bones from the entity's transform. Never
   seen in the probe log, untested with a turned pose. Say what happens if it is set.
5. **Gating and hook lifetime.** Menu, loading, player gone, `+0xC0` reused by another entity, untick then tick,
   unload and reload in one session with the DLL pinned. Also game delta time being 0.
6. **The off-game tests.** Check they would actually fail for a wrong result, and name what they don't cover.
7. **C1 to C3 (`AimAssist.cpp`).** Only compiled. Look for: C1 dropping a good gain in a loop, the C2 write on the
   release frame (locks, threads, file cost per press), and Agent 1's claim that writing a setting on unload would
   deadlock. C3 leaving the aimbot stuck "not ready".

## Output

Write `docs/reviews/spin.md` in the notes repo:

- First line: the verdict, `OK`, `FIX THEN OK` or `NOT OK`.
- "Safe to install for the in-game test as-is?" yes or no, with any conditions.
- A findings table: ID, severity (Critical, High, Medium, Low), file and line, the concrete failure scenario,
  suggested fix.
- What you could not check.

Don't report style or naming. A finding needs a way it goes wrong.

Commit and push that file to the notes repo (`main`) without asking. Short, casual commit message, no AI attribution,
keep commit signing on. Don't commit anything in the SDK clone.

## Stop and ask the user if

- A check needs the game running or anything installed.
- Anything would touch online features.
- The branch or diff range above doesn't match what you find.

Reminder: review only, offline project, no installs, no edits to the implementation.
