# Agent 2: review the split colour chams

## Role

You are the reviewer for Hitman Hacks, a single-player, offline-only mod for HITMAN World of Assassination, built as an
internal DLL on ZHMModSDK. Another agent wrote this code. **Try to break it**, don't confirm it works. Distrust its
report: read the code and the exe yourself. Don't edit implementation files. This task is approved: no plan approval.

Ground rules, never break them:

1. Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
   anything that talks to the game's servers.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. Never install into the game folder, never launch the game.
4. Never push to the upstream ZHMModSDK remote.

The user isn't a programmer, and **the build is already installed** (`GlowProbe.dll`, SHA-256 starts `c253da32`), put
there before this review. So say early and plainly whether it is safe to keep using.

## Where the code lives

All mod code is in `C:\Users\superCookie\Desktop\hitman hacks` (`Mods/`, `tools/`), pushed to `origin`. The SDK clone
`C:\Users\superCookie\projects\hitman-aim\ZHMModSDK` stays on branch `hitman-hack`. Build with `build-aim.bat`; output
is in the clone's `_build\x64-Release`. `PROJECT.md`, "Where the code lives", and `sdk/README.md` have the rest.

## What to review

`git diff 86318f5..25ceb04 -- Mods/GlowProbe tools`. The SDK is unchanged.

- Spec: `docs/specs/chams.md`. Task: `docs/handoff-prompts/agent-1-chams-split.md`.
- Notes: `docs/reviews/chams-split-impl.md`.
- The chams under it (`docs/reviews/chams-impl.md`) were never reviewed. Read that code where the new code leans on it.
- Game build 3.300.1.0. Use a copy of the exe for static reading.

What the new code does: in test 2 a MinHook detour on `DrawInstinct` (`0x133FF40`) calls the game's drawing, then finds
our NPCs (type 24) in the view's lists, sets their type byte (node `+0x61`) to 29, calls the drawing again with its own
copy of the lists, and sets them back.

## Where to look, in order

1. **Threads.** Can anything read, write, move or destroy a node while the hook has its byte at 29? The notes' route
   (`0x1199A30` to `0x11DF110`) is partly inferred. Nodes are destroyed from places that weren't followed. Check.
2. **The second call.** Are all arguments right, including the copied list's layout and whatever the function expects to
   own or grow? Does calling it twice leave state behind (pools, stencil, view fields, resource states, command list)?
   Is there room in whatever it fills per frame when called up to 5 times?
3. **Restore.** Every exit path, including an exception or early return inside the second call. What is left if a level
   is torn down in between?
4. **Hook life.** Switching it on and off while the game runs, a thread inside the detour, mod unload, a foreign hook,
   recursion, two views drawing at once.
5. **Reads.** Each guarded read, the list bounds (4,096, 124 shapes, 31 a call), stale pointers, off-by-one.
6. **The older safety.** Type overrides and colours must be put back on off, death, level change, restart, load and
   unload. The notes admit one path that logs a failed take-off and gives up.
7. **Tests.** The drawing in `tools/glow` is a stand-in. Say what that leaves unproven.

The worst outcome here is a crash of the user's game. Online features are not in scope of the change; say if you find
otherwise.

## Report

`docs/reviews/chams-split.md`:

- First lines, plain English: **OK, FIX THEN OK, or DON'T USE**, and whether to roll back now (rollback: copy
  `projects\hitman-aim\glow-builds\bb45e4c6\GlowProbe.dll` over `Retail\mods\GlowProbe.dll`, don't do it yourself).
- Findings by severity (Critical, High, Medium, Low), each with file and line, the failure scenario, and whether you
  saw it or inferred it.
- What you checked and found fine, and what you couldn't check.

No in-game result exists for this build when this prompt was written. If `PROJECT.md` or `docs/logs/` has one by now,
use it. Plain commit messages, **no AI attribution, session links or trailers**, signing on, pushed, clean tree. Don't
edit `PROJECT.md`: put the entry you would have added at the end. Finish with a few lines the user can read on a phone.
