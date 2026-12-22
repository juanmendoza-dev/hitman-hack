# Hook fix: implementation notes

Branch `hook-fix` off `anti-aim` (`6c118f3b`), worktree `ZHMModSDK-headbone`, pushed to `mine`. Only
`Mods/AimAssist` and `tools/spin` changed. `BUILD OK`, no new warnings. **Not installed, not run in the game.**
`AimAssist.dll` SHA-256 `69e157f7c07131386c0bccddeb73442bf839d68001c63072f5119768280e1f09`.

| Commit | What |
|---|---|
| `8426dde5` | MinHook errors logged by name, free memory near the target logged on error 9 |
| `0d1b9864` | a MinHook failure no longer locks the boxes, the next tick tries again |
| `3e8be6b7` | hooks created when the mod loads |

## What I found

- MinHook 1.3.4 needs a free 64K-aligned address within 1 GB of the function it hooks (`buffer.c`; the "512MB" comment
  there is out of date). With none, `MH_CreateHook` returns 9.
- **Reproduced off-game.** With every free region in that range reserved, the old `Spin.cpp` prints the same lines as the
  user's log, error 9 included, and the box stays locked.
- **Still inferred:** that the game had filled this range on 2026-12-21. The test proves full memory gives this error, not
  that it was full that day. Error 9 can also mean Windows refused the allocation. The new log line tells the two apart.

## What changed

- **Early creation.** `AimAssist::Init` calls the new `Spin::CreateHooksEarly`. It creates both hooks, disabled. The game's
  code is only patched when a box is ticked, as before.
- **Order kept:** build check, unique patterns, DLL pin, then the hooks. The build check (`m_Bones.Init`) moved from
  `OnEngineInitialized` to `Init`, since it only reads the exe header.
- **Retry.** If early creation fails for any reason, the first tick tries again. After a MinHook failure on a tick the text
  is "MinHook failed, tick to try again (see the log)" and the box stays clickable. A missing or ambiguous pattern on a
  tick, or the wrong build, still locks it.
- **Outer created, inner failed:** the outer hook is removed again, so a retry can't hit `MH_ERROR_ALREADY_CREATED`.
- **Log.** On error 9: `[Spin] within 1 GB of 0x...: N usable free region(s), M usable address(es), last error E`.
  - N = 0: the range was full. That confirms the cause above for that launch.
  - N above 0: something else. E is the Windows error, for example 1455 when the PC is out of memory.

## Side effects

- **The DLL is now pinned on every launch**, not only after a tick. Unloading and reloading AimAssist in the mod menu keeps
  the old DLL in memory, so a new build needs a game restart. No second hook is created on reload.
- Startup takes about 0.05 to 0.1 s longer (the pattern scan). The first tick no longer has that freeze.

## Off-game tests (`tools/spin`, output in `spin_test_output.txt`)

All pass, old ones included. New: `spin_create_test.cpp`, one process per scenario.

| Scenario | Result |
|---|---|
| Range full, then tick | Error 9, box unticked and clickable. After freeing the range the next tick works |
| Created early, then range filled | Tick, untick and tick again work |
| Early creation fails | A tick retries, and works once there is room |
| Inner hook can't be created | Outer taken back, a retry works |
| Unload and reload | Nothing created twice, off after the reload, tick works |
| Pattern gone / wrong build | No hook, box locked |
| Free memory count | A 192K hole is counted as 1 region, 3 addresses |

## Untested

- Everything in the game. Above all, whether there is always room at load time.
- Creating the hooks inside the SDK's `DllMain`, where `Init` runs on a normal launch. MinHook's create call only allocates
  memory there, and the SDK already finds its own patterns at that point.
- Unload and reload in the real mod menu. The test only calls the same functions.
- MinHook failing while it switches the hooks on or off. The retry covers it in code, but no test forces it.
- Look down in the game, which has not worked once yet because of this bug.

## Test steps (offline)

Ask Agent 0 to install it first, with the game closed. The failure looks intermittent, so do this on **at least 5 separate
game launches**:

1. Start the game and load a mission. Don't tick anything before 47 is standing in the level.
2. On the Misc tab, tick **Spin**. He spins. Untick it.
3. Tick **Look down**. His head bends. Untick it, then tick it again.
4. On at least one launch, play for 10 minutes or load a second mission before the first tick.
5. Quit the game fully before the next launch.

If a box shows "MinHook failed", tick it once more, note whether that helped, and save `ZHMModLoader.log` before starting the
game again. On a good launch the log has `[Spin] hooks created (disabled)` before `Mod aimassist successfully loaded`.

Then once: unload and reload AimAssist in the mod menu and tick Spin. After that, run the steps in `anti-aim-impl.md`.

## For Agent 2

Start with `CreateHooksEarly`, `CreateHooks`, `CreateHook` and `LogMemoryNear` in `Spin.cpp`, then `CanTick` and
`AimAssist::Init`.
