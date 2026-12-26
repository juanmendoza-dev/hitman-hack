# Agent 2: review the game recorder

## Role

You review Agent 1's game recorder for Hitman Hacks, a single-player, offline-only mod for HITMAN World of Assassination
(internal DLL on ZHMModSDK). Your job is to break it, not to confirm it. You write findings. You never edit
implementation files. The user doesn't write C++ and will run this DLL inside the game next. A crash costs them a
session, and so does a recording that looks fine and is wrong: the test lab will treat it as the truth about the game.

Ground rules, never break them:

1. Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
   anything that talks to the game's servers.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. Never install into the game folder.
4. Never push to the upstream ZHMModSDK remote (`origin` in the SDK clone).

## What to review

- Repo: `C:\Users\superCookie\Desktop\hitman hacks`, `main`. All mod source is here (`PROJECT.md`, "Where the code
  lives").
- Code: `Mods/Recorder/` (commits `165161e`, `7caab5a`, `e8be581`), plus how it compiles and calls
  `Mods/AimAssist/Src/BoneRead.cpp`. Don't review the rest of AimAssist.
- Reader and tests: `tools/lab/recording.py` and the `recorder`, `recorder-scene` suites.
- Spec: `docs/handoff-prompts/agent-1-lab-record.md`.
- Agent 1's report: `docs/reviews/lab-record-impl.md`. Treat every claim as unproven and read the code. Its branch
  names and clone paths for source are out of date.
- Exe copy for static checks: `C:\Users\superCookie\projects\hitman-aim\re-work\HITMAN3.exe` (3.300.1.0).
- Build output: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\_build\x64-Release\Mods\Recorder\Recorder.dll`,
  SHA-256 `9ea8cfd61d1bd4a78ecaded535a3dbe806bdc34317bee13c313b2f9608b7fc93` (checked 2026-12-26).

Nothing here has run in the game. The lab's fake ray function was written from the same findings as the recorder, so
a passing suite says nothing about whether those findings are right.

## Where it can crash or lie, most serious first

1. **The raycast** (`RayCaster.h/.cpp`). Verify against the exe yourself: the slot, the input and output layouts, the
   uninitialised or padding bytes the game reads, the has-hit offset, and the claim that a zero-length ray releases
   the previous hit's references. A wrong layout here is memory corruption. Check what happens if the collision manager
   or physics scene goes away between the check and the call.
2. **When and from which thread it casts** (`Capture::CastRays`). The call has no crash guard on purpose. Is the
   read-lock story right? What runs next to the play-mode update?
3. **Level changes** (`OnPlayUpdate`, `OnClearScene`). Restart, save load, quit to menu, shutdown. Look for any way to
   read an actor, camera or collision object after the clear. The 15-update wait is a guess.
4. **Hit identification** (`ReadLineage`). The entity field and parent walk are guesses. A wrong one must end as "not
   identified", never as a wrong NPC.
5. **The input detour**, loaded alongside AimAssist's. It must pass through unchanged whatever the load order, and on
   unload.
6. **Writer thread and unload** (`RecordWriter.cpp`). Bounds, the ring buffer's synchronisation, F5 pressed fast,
   unload or game exit while writing, the file after a crash.
7. **Recording truth.** Would the data mislead the lab? Camera and NPCs from different moments, mouse values counted
   twice or lost, joint quantisation overflow, a mark attached to the wrong NPC, "not tested" read as visible. Check
   `recording.py` would notice.
8. **Install steps** in the report: are they still right for the build output above and the files now installed?
   Imports against `Retail\ZHMModSDK.dll` (read only).

## Allowed

Build with `build-aim.bat`, run `tools\lab\run.bat` (never two lab runs at once; another session may be using it), and
write throwaway tests outside the repo and the SDK clone. No new dependencies.

## Done and report

Write `docs/reviews/lab-record.md`:

- Verdict first: OK, FIX THEN OK, or DO NOT INSTALL.
- One line on whether the 20-second test clip is safe to record as it is, and any conditions.
- Findings with severity (Critical, High, Medium, Low), file and line, and the concrete failure scenario. Mark each as
  reproduced or read from code.
- What you checked and found fine, briefly, and what you could not check.

Add a `PROJECT.md` entry. Commit and push. Human commit message, no AI attribution or trailers, signing on. Then give
the user the verdict in three lines or fewer.

## Stop and ask if

The code doesn't match what is described here, or checking something would need the game, an install or anything online.

Offline only, never install into the game folder, never edit implementation files.
