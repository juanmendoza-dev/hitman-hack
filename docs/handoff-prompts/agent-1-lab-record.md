> **Moved 2026-12-26.** Mod source, build and pushes are in this repo now. `PROJECT.md`, "Where the code lives",
> overrides every SDK clone path, branch, worktree and `mine` remote named below.

# Agent 1: game recorder for the test lab

## Role

You are the implementer for Hitman Hacks, a single-player, offline-only mod for HITMAN World of Assassination, built as
an internal DLL on ZHMModSDK. The user doesn't write C++. Build a recorder: a small separate mod that saves what the game
does while the user plays, so the test lab can later replay real data instead of a made-up world.

Why it matters: the next feature is chams (NPCs green when visible, red when blocked), and the user wants to prove it in
the lab alone before playing it. A recording that is wrong or missing something costs them another game session.

Ground rules, never break them:

1. Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
   anything that talks to the game's servers.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. Never install into the game folder. The user asks Agent 0 for that.
4. Never push to the upstream ZHMModSDK remote (`origin` in the SDK clone). The user's private remote is `mine`.

## The user may be away

Take the sensible default on small things and note it in the report. Stop and ask only for an install or download, or a
change to the scope below. This task is approved: skip brainstorming and plan approval.

## Read first

- In `C:\Users\superCookie\Desktop\hitman hacks`: `docs/specs/test-lab-roadmap.md` (this is stage 9, moved to the front),
  `docs/reviews/test-lab-impl.md`, the latest entries of `PROJECT.md`. Don't read all of `docs/`.
- `tools/lab/scenarios.cpp` and `tools/perf/stand_in_sdk.cpp`: what the lab fakes today, and so what a recording must
  replace.
- SDK: `Glacier/ZCollision.h`; raycast users in `Mods/Editor/Src/Editor.cpp` (about line 1150),
  `Mods/FreeCam/Src/FreeCam.cpp` (about line 325) and `HasClearLineOfFire` in `Glacier/ZCover.h`.
- `Mods/AimAssist/Src/AimAssist.cpp` (how it reads actors, camera and look input) and `BoneRead.h`.

## Environment

- SDK clone: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`. It is clean, on `bonememprobe3`, and has a `_build`.
  Make branch `record` off `recoil` (`ff79c34d`, the installed build) here.
- Don't switch the branch in `ZHMModSDK-headbone`: the lab builds the mod from it (branch `menu`).
- Build with `build-aim.bat`, `RUSTUP_TOOLCHAIN=nightly` set. Visual Studio 2026 Community, MSVC 14.50.
- Game 3.300.1.0. Exe copy: `..\re-work\HITMAN3.exe`. Lab: `tools\lab\run.bat` (about 90 s; never two runs at once).

## Checked, and not checked

Checked in source or in the game:
- The installed AimAssist reads actors, foot positions, camera, head bones and skeletons correctly (user tested).
- `ZCollisionManager::RayCastClosestHit` is declared in the SDK and called by the Editor and FreeCam mods.
- `mods.ini` has `hide_sdk_menus = true`, so don't count on the SDK's menus for controls.

Not checked, verify each and say how:
- That the raycast works on this build from where you call it: the vtable slot, the struct layouts, which thread and
  update phase are safe.
- Which `ERayLayer` means "a wall blocks the view". Line of fire is not the same thing: glass, bushes, crowds and fences
  may differ.
- Whether the ray hits the target NPC or 47 first, and how to filter or recognise that.
- What `ZRayQueryOutput`'s resource pointers and array do on destruction.
- How two mods' detours on `ZInputAction_Analog` chain.
- Which hotkeys are free.

## The task

1. **New mod `Mods/Recorder`,** its own DLL. Don't change AimAssist. You may compile its `BoneRead.cpp` into the recorder.
2. **Read only.** No writes to game memory, no changed input values. Input detour passes everything through. Raycasts are
   the one call into the game.
3. **Per frame, record:** time; scene changes and pause or loading state; camera transform and projection (FOV, so zoom
   shows); 47's position; the raw mouse look values and the aim button; for NPCs in range: a stable per-recording id,
   alive or dead, root transform, head and skeleton joints (or the BoneFail reason).
4. **Visibility data:** for the nearest NPCs, rays from the camera to the head and several joints, on more than one
   candidate layer, with hit or not, hit distance and whatever identifies what was hit. Recording raw results from
   several layers lets the right rule be chosen later without recording again. Cap rays per frame and record which NPCs
   were skipped, so "not tested" never looks like "visible".
5. **Ground truth marks:** hotkeys for "the NPC nearest my crosshair is clearly visible to me" and "is clearly hidden".
   This is the only evidence that doesn't come from the raycast itself, so the chams test depends on it. A third mark
   for "partly visible" is welcome.
6. **Controls and feedback:** hotkeys to start and stop, and a small on-screen sign showing recording, elapsed time, file
   size and the last mark. Off at launch. Nothing runs when not recording, beyond the hotkey check.
7. **File:** versioned binary with the game build and the settings in the header, written under `Retail\mods\recordings\`.
   No disk writes on the game thread, no heap allocation per frame, bounded buffer. A dropped frame is counted and
   visible. A file cut off by a crash still reads up to the cut. Aim for a 5 minute session under 300 MB.
8. **Edge cases:** menus, loading, death, restart, save load, no camera, no player, NPC array changing, disk full. No
   crash and no stale pointers kept across frames.
9. **Reader `tools/lab/recording.py`:** loads a file, validates it, prints a plain summary (length, NPCs, alive/dead,
   read failures, ray counts, marks, dropped frames) and flags nonsense such as NaNs or teleporting NPCs.
10. **Lab suite:** the recorder's real writer, fed made-up frames, round-trips through the reader, including a truncated
    file. Each new check is turned red by a planted bug.

Not in this task: replay in the scenes, chams, anything that changes how NPCs are drawn.

## Constraints

- SDK side: only `Mods/Recorder` and the one `MODS` line in the root `CMakeLists.txt`.
- Repo side: `tools/`, `docs/`, `.gitignore`, `PROJECT.md`. Recordings and build output are never committed.
- No new dependencies, no installs, no network, no launching the game.

## Done

- `build-aim.bat` says BUILD OK and `Recorder.dll` exists. `AimAssist.dll` is not rebuilt from changed source.
- `tools\lab\run.bat` passes with the new suite.
- `docs/reviews/lab-record-impl.md` has: a short plain summary; what is recorded and the file format; the raycast
  findings, each marked SEEN or GUESS; what the stand-in can't test; exact install steps (files, `mods.ini`, rollback)
  for Agent 0; and **the recording session script** for the user: about 5 to 10 minutes, numbered steps, with AimAssist
  features off, covering NPCs in the open, behind walls, partly covered, behind glass or bushes, seated, in a crowd,
  dead, scoped, moving fast, and a restart, with marks pressed throughout.
- **Self-check:** null checks on each pointer, loop bounds, no pointers kept across frames, no allocation per frame,
  every game call and hook listed, files within scope, what is untested.

Agent 2 reviews this before it is installed (new mod, hook, raycasts into the game), so list what you are least sure of.
Add a `PROJECT.md` entry. Small commits, human messages, no AI attribution or trailers, signing on, clean trees, repo
pushed, `record` branch pushed to `mine`. Finish with a few lines the user can read on a phone.

Offline only, read only, never install into the game folder.
