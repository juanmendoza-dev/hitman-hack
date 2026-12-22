# Agent 1: fix "unavailable: MinHook failed" on Spin and Look down

## Role

You are the implementer for Hitman Hacks, a single-player, offline-only mod for HITMAN World of Assassination, built as
an internal DLL on ZHMModSDK. The user doesn't write C++ and tests in-game. This file is the whole spec.

Ground rules, never break them:

1. Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
   anything that talks to the game's servers.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. Never install into the game folder. The user asks Agent 0 for that.
4. Never push to the upstream ZHMModSDK remote (`origin` in the SDK clone).

## The bug

2026-12-21, first run of the anti-aim build: both boxes greyed out, "unavailable: MinHook failed (see the log)".
Log saved in `docs/logs/2026-12-21-antiaim-minhook-fail-ZHMModLoader.log`:

```
[Spin] pattern BuildSkinningMatricesJob: 1 match(es), first at RVA 0x11CF7D0 (expected 0x11CF7D0)
[Spin] pattern BuildSkinningMatrices: 1 match(es), first at RVA 0xE72EE0 (expected 0xE72EE0)
[Spin] MH_CreateHook (outer) failed: 9
```

- 9 is `MH_ERROR_MEMORY_ALLOC`.
- The patterns matched, so it isn't a game update or a bad offset.
- `CreateHooks` did not change in anti-aim, so the older builds can hit this too. Spin worked in earlier sessions.

**Likely cause (inferred, not proven):** MinHook needs free memory near the target (check the range in the version
used). We create the hooks only on the first tick, when the game may already have filled it. The game was closed before
its memory could be inspected.

Also wrong: one failure sets `Status::HookFailed`, which locks both boxes until the game restarts.

## Environment

- Notes repo (logs, tests, reports): `C:\Users\superCookie\Desktop\hitman hacks`, branch `main`.
- Code: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone`. Make branch `hook-fix` off `anti-aim`
  (`6c118f3b`), which is installed. Don't make another worktree, disk is tight.
- Build: `build-aim.bat` in that folder, with `RUSTUP_TOOLCHAIN=nightly`.
- Code to change: `Mods/AimAssist/Src/Spin.cpp` (`CreateHooks`, `SetEnabled`, `SetTicked`, `Start`).

## What to do

1. **Reproduce off-game first (`tools/spin`).**
   - Reserve every free region in MinHook's range around the target, then create the hook. Expect 9. If you don't get
     it, stop and report.
   - Create the hooks first, then fill the range. Enable, disable and enable again must still work.
2. **Create both hooks, disabled, as early as possible.** Enable them only on a tick. Prefer the plugin's `Init` over
   `OnEngineInitialized` if the module base and build check are available there.
   - Keep the build check, the unique-pattern checks, and the DLL pin before creation.
   - The pin now happens on every launch: check unload and reload, and never create a hook twice.
3. **Allow a retry.** If early creation fails, a tick tries again. Handle "outer created, inner failed": a plain retry
   would return `MH_ERROR_ALREADY_CREATED`.
4. **Log better.** Use `MH_StatusToString`. On error 9 also log how many usable free regions are in range, so the next
   log confirms or rules out the cause.

## Constraints

Only `Mods/AimAssist` and `tools/spin`. No SDK change, no new hook targets, no change to the pose maths. No behaviour
change with both boxes off apart from the disabled hooks existing.

## Done

- `BUILD OK`, no new warnings, old and new off-game tests pass.
- `docs/reviews/hook-fix-impl.md`: what you found, what you changed, what is untested, test steps. The test must load a
  mission first and then tick each box, over several game launches, since the failure looks intermittent.
- Small commits. Push the code with `git push mine hook-fix` and the notes with `git push`. Human commit messages, no AI
  attribution, keep signing on.
- Tell the user in a few lines what was fixed and what is untested.

## Stop and ask if

The failure doesn't reproduce, you need an SDK change, or anything would touch online features.
