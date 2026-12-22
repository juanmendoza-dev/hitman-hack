# Agent 1: make the mod as close to free as possible (performance pass)

## Role

You are the implementer for Hitman Hacks, a single-player, offline-only mod for HITMAN World of Assassination, built as
an internal DLL on ZHMModSDK. The user doesn't write C++ and tests in-game. This file is your task.

Ground rules, never break them:

1. Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
   anything that talks to the game's servers.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. Never install into the game folder. The user asks Agent 0 for that.
4. Never push to the upstream ZHMModSDK remote (`origin` in the SDK clone).

## Goal

The user wants the mod to feel native: no measurable cost to the game, with features off and with everything on.
The repo will go on the user's resume, so every claim needs a number behind it.

"Zero cost" isn't possible. The target is: **with every feature on, in a crowded mission, the difference from the mod
not being loaded is within run-to-run noise** (average FPS and 1% low). If you can't get there, say what is left and why.

## Environment

- Notes repo (specs, reports, tools): `C:\Users\superCookie\Desktop\hitman hacks`, branch `main`.
- Code: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone`. Make branch `perf` off `hook-fix`
  (`3e8be6b7`). Don't make another worktree, disk is tight.
- Build: `build-aim.bat` in that folder, with `RUSTUP_TOOLCHAIN=nightly`.
- Game: 3.300.1.0.
- `hook-fix` is installed but has no recorded in-game result yet. Keep its behaviour.

## Where to look (from a skim, not measured: verify each)

Mod code is in `Mods/AimAssist/Src`.

| Path | Runs | What I saw |
|---|---|---|
| `AimAssist::OnFrameUpdate` | game thread, every frame | Runs about ten steps even with everything off (clock, key reads, look harvest, nudge, aimbot, actor type check) |
| `CollectActors`, `UpdateEspFrame` | game thread, ESP or aimbot on | One pass over the actor array, `IsAlive` per actor, mutex plus frame copy |
| `BoneRead.cpp`, `SkeletonEsp.cpp` | game thread, aimbot or skeleton on | Readability checks by working-set query, with `VirtualQuery` as fallback. Likely the largest CPU cost (guess) |
| `ZInputAction_Analog` detour | every analog input read, unknown thread | Cheap when idle. With Aimbot ticked: name copy and up to four hash compares per call |
| `Spin.cpp` detours | every skinned entity, only while enabled | Fast path for non-47 entities. Check the real cost in a crowd |
| `OnDraw3D`: boxes, tracers, skeletons | render thread | Locks, copies, one `DrawLine3D` per line, thickness drawn as repeated lines |
| SDK side: `ZHMModSDK` renderer and hook dispatch | both | `DrawLine3D` batching and the cost of an idle SDK hook. I haven't read it |
| Build settings | - | Check optimisation level, LTO and `/arch`. I haven't checked |

The nudge test, probe window and markers are old research code that still sits in the per-frame path.

## What to do

1. **Measure first.** Add low-overhead timing per subsystem (game thread and render thread): calls per frame, average,
   p99, max, in microseconds. Put it behind a toggle that costs nothing measurable when off, and dump to the log.
   Commit this alone, on top of the current behaviour, and keep that DLL aside as the **baseline build**.
2. **Benchmark off-game** what you can, against stand-ins or a copy of the exe, as `tools/spin` does. Report before and
   after for each change.
3. **Rank by cost, then optimise in that order.** Likely candidates, none of them assumed:
   - nothing at all runs for a feature that is off, including hooks and frame steps;
   - fewer system calls in bone reads;
   - no locks, allocations or large copies on hot paths;
   - less work for actors that can't be seen or aren't needed;
   - batched or cheaper drawing;
   - compiler and linker settings.
4. **One change per commit**, each with its measured gain. Drop changes that don't show one.
5. **Give the user an A/B test**: mod not loaded, baseline build, optimised build. Same mission, same spot, same
   camera. Say how to record average FPS and 1% low (for example PresentMon or CapFrameX, checked, not from memory),
   with the frame cap and V-Sync off, at least three runs each. Include a CPU-bound setting (crowd, low resolution),
   or the game's GPU load will hide the difference.

## Constraints

- **Speed must not cost safety.** Don't remove or weaken a readability check, bounds check, NaN check or lifetime rule
  unless you replace it with something as safe and show why. If the only gain needs that, stop and ask.
- No behaviour change the user can see: aim feel, ESP contents, spin, look down and the UI stay as they are. A lower
  update rate or a shorter range is a behaviour change.
- `Mods/AimAssist` and `tools/` only, plus SDK renderer or hook-dispatch changes **if measurement shows the cost is
  there**, each in its own commit and listed in the report. No new game offsets or hook targets without asking.
- Removing the old research code is allowed only after asking the user.
- You can't run the game. Never report an in-game gain you didn't measure.

## Done

- `BUILD OK`, no new warnings, old and new off-game tests pass.
- `docs/reviews/performance-impl.md`: the cost table before and after, what each commit bought, what you tried and
  dropped, the DLL hashes of both builds, what is untested, and the user's test steps.
- Small commits. Push the code with `git push mine perf` and the notes with `git push`. Human commit messages, no AI
  attribution, keep signing on.
- Tell the user in a few lines what got faster, by how much, and what is still unmeasured.
- Recommend an Agent 2 review if you changed threading, memory reads, hooks or the SDK.

## Stop and ask if

A gain needs weaker safety checks, a visible behaviour change, a new offset or hook target, or anything would touch
online features.
