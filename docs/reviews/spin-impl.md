# Spin: implementation notes

Branch `spin` off `spinprobe` (`2e872faf`), worktree `ZHMModSDK-headbone`, pushed to `mine`. Only `Mods/AimAssist`
changed. **Built and tested off-game. Never run in the game, not installed, not reviewed by Agent 2.**

| Commit | What |
|---|---|
| `84f3b91d` | C1: a stored gain is dropped when the target is lost before the gain was confirmed |
| `91aeb68b` | C2: a pending gain save or delete is written on the frame the press ends |
| `c24a3d60` | C3: a stored `u_ref` that is too large is dropped |
| `973bdbdd` | `SpinPose.h`: the pose maths |
| `67a8e4c6` | `Spin.cpp/.h` replace `SpinProbe.cpp/.h`; ring, logging and rig check gone |
| `fdf092c3` | checkbox and slider on the Misc tab |

`BUILD OK`, no compiler warnings. `AimAssist.dll`: 2459648 bytes, SHA-256 `1673a59d...acdb1`, same imports as before.

## Where the build differs from the spec

1. **C2 is not flushed on unload, because that would hang the game.** `ModLoader::UnloadMod` holds `m_Mutex` exclusively
   while it deletes the plugin (`ModLoader.cpp:334`, `357`). `SetSetting` and `RemoveSetting` go through
   `GetModSettings`, which locks the same mutex again (`:427`). `CleanupUI` runs under it too. Instead the write happens
   on the frame the press ends, not one frame later. Still open: quitting or unloading in the middle of a press loses a
   write that was waiting for it to end.
2. **Parent table length:** the check is "at least count", not "equals count". The exact length was never confirmed
   (`bone-head-index-research.md`), only the first `count` entries are read, and a strict check could have switched the
   spin off silently.
3. **Status text:** the text next to the checkbox says "on, spinning", or why 47's pose was passed through.

## What the disassembly and the test settled

- **Quaternion order:** `rot * conj(y)` with `rotate(y, pos)` is right. `y * rot` is wrong. Sign constant at
  `0x141d50e30`: `00000000 00000000 80000000 80000000`.
- **Bone 0's skinning matrix is always identity** (`0xe729ff`), whatever the pose says. Any vertex bound to bone 0 alone
  will not spin. Turning bone 0 in the pose therefore has no visible effect; it is still turned, as the spec says.
- **Tail:** `count * 12` bytes at `(count + 1) * 32`, one scale per bone. It sets flag bit 4 in the call to `0xe725b0`,
  which only tests bits 1 and 2.
- **Flag bit 2** (transform block present and its byte `+0x40` above 0) rewrites the listed bones from the entity's own
  transform (`0xe726a0..0xe72978`). Its effect on a turned pose is untested. Block was null in the probe records looked at.

- **Outer function (`0x11cf7d0`) read to its `ret`:** only the two hooked calls turn a pose into matrices. The rest blanks
  the matrices of unused bones, and blends and copies the game's own previous pose (`0x11cf920`, `0x11cfa1c`). The spin
  never writes either pose, so it can't build up there.

## Off-game tests (`tools/spin`, output in `spin_test_output.txt`)

They map a copy of the exe into memory and call the game's own `0xe71fd0` and `0xe72ee0`, so nothing about the
convention is assumed.

- **Maths:** 200 random rigs, poses and angles, with and without a tail. Every skinning matrix but bone 0's equals the
  original then the yaw, largest error 8e-6. Controls: an unturned pose and `y * rot` both fail the same comparison.
- **Hooks:** the real `Spin.cpp`, with SDK stand-ins. Pattern scan, MinHook patching, both calls of a job, other
  entities bit-identical, every pass-through path but "no pose", an unreadable pose, untick and tick again, `Stop`.
  8 threads ran jobs while the angle moved: no bad result.
- **Not covered there:** the outer function's own body (`0x11cf7d0` needs live game objects, so a stand-in replaces it).

## Self-check

| Check | Answer |
|---|---|
| Allocation, lock or log call in a detour | None |
| Writes to game memory | None, except MinHook's two prologue patches while ticked |
| Every read of the pose and rig inside `__try` | Yes, `CopyTurnedPose`. The original is called outside it |
| Original called with all seven slots, original pose on any failure | Yes |
| Game pointers kept across frames | One, compared and never followed |
| Box off | Hooks disabled, the game's own bytes are back |
| Memory | About 23 KB of thread-local buffer per thread in the process |

## Untested

- Everything in the game: how it looks, shadows, reflections, motion blur, Z being up.
- Call 1 (previous pose). It never ran in the probe log. Off-game it uses the previous frame's angle.
- Smoothness: jobs run on worker threads, so a job may see this frame's or the next frame's angle.
- Disguise change, save and load, cutscenes.
- Game time: the angle uses `m_GameTimeDelta`, which other SDK mods use too, but this mod never has. If it were 0, the
  text would say "on, spinning" while 47 stays still.
- Unloading and reloading AimAssist in one session after a tick.
- **C1 to C3 have only been compiled.** No test runs them.
  C1 can also drop a good gain: a live target lost before the soft start is over (it restarts for 1 s after a shot) ends
  the press, and the next press measures again with a small twitch.
  After C3 drops a stored `u_ref`, the next press can say "not ready: move the mouse sideways" until 30 sideways frames
  are measured. That is expected.

## For Agent 2

Start with `CopyTurnedPose`, `PickPose`, `OuterDetour` and `FrameHook::OnFrameUpdate` in `Spin.cpp`, then the C1 to C3
hunks in `AimAssist.cpp`. The in-game steps are in `docs/specs/spin.md`.
