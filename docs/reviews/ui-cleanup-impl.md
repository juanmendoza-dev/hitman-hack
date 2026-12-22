# Menu cleanup: implementation notes

Branch `ui-cleanup` off `tracers` (`5bef2c70`), head `70194e65`, worktree `ZHMModSDK-headbone`, pushed to `mine`. Only
`Mods/AimAssist` changed (about 200 lines added, about 1350 removed). **Built and installed 2026-12-21. Not tested in the game yet.**

`BUILD OK`, no compiler warnings (the `binrw` notice comes from a Rust dependency, as before). Of the commits,
only the last three were built. `AimAssist.dll`: 2287104 bytes, SHA-256 `90473349...51573c`.

## What the menu has now

| Tab | Groups |
|---|---|
| Aimbot | Toggle, one line when something is wrong. **Targeting:** FOV, Range, Use head bone, Aim offset up, Head height. **Movement:** Lock speed, Strength, Lead, Hard lock. **Switching:** Auto switch target, Retarget delay |
| ESP | **Boxes:** ESP on, Tracers, Max distance, Box colour. **Skeleton:** Skeleton ESP, Colour, Thickness, Range |
| Misc | **Spin:** Spin, Spin speed. **Appearance:** Accent colour, Reset, Window opacity, UI scale, Reset UI settings. **Keys**, build line |

- Status bar: `Aimbot on | ESP on | 144 fps`, plus the problem when there is one.
- Most explanations are hover tooltips.
- Greyed out: Aim offset up without the head bone, Retarget delay without auto switch, everything on the ESP tab without
  ESP, skeleton settings without Skeleton ESP, Spin speed without Spin. Head height is never greyed out.

## Removed

- Both Advanced headers, Look inputs and the two name pickers, the key lines, "Aim at", "Check actor type read", the
  aimbot status readout, the "time to on target" list, the dump buttons, the help paragraphs, the "Ready" line.
- NPC and box counts, "Skeleton reads per frame" (stays at 12), skeleton stats, UI cost.
- The nudge test's window, controls, status and dump.

Functions deleted:

- `AimAssist`: `DrawAimbotAdvanced`, `DrawAimbotStatus`, `DrawAimbotReadiness`, `IsAimbotReady`, `DrawReactLog`,
  `LogReactLog`, `LogAimbot`, `CopyAimbotStatus`, `DrawSkeletonStats`, `LogSkeletonEsp`, `DrawUiCost`, `DrawNudgeWindow`,
  `DrawNudgeControls`, `DrawNudgeStatus`, `LogNudge`, `CopyNudgeStatus`, `DrawLookInputs`, `LogLookInputs`,
  `DrawNameCombo`, `DrawAimKeyState`, `LogOutputLifetime`.
- Helpers: `LogTrace`, `FormatMeasured`, `FormatMs`, `ReactSourceName`, `URefSourceName`, `ActorTypeName`,
  `IsHistoryLookName`, `DescribeActorTypeCheck`, `DescribeBoneCost`, `DescribeCalibration`, `DescribeFails`,
  `DescribeHeadPoint`, `DescribeNextLock`, `DescribeReactEntry`.
- Structs: `UiCost`, `ReactText`.

New: `FindAimbotProblem`, `IsRoutineStop`, `DrawToggle`, and `ProblemText` in `Spin.cpp`.

## Problem messages

`FindAimbotProblem` feeds the line under the toggle (with details) and the status bar (short). In this order:

1. The aim key binding failed. Shown even with the aimbot off.
2. Aimbot on but not ready: "move the mouse sideways, then hold right mouse".
3. Aimbot on and the last press ended on a problem, for example "stopped: camera jumped". "no target" shows too, because
   it says why nothing locked.

Normal endings are hidden: right mouse released, menu opened, unticked, pause, new scene, End, target died. A target
death still shows when auto switch gave up. A stop message that isn't on that list always shows.

**Difference from before:** with the aimbot off, the "not ready" hint no longer shows. The mod only looks for the mouse
while the aimbot is on, so it would have shown on every launch.

## The window is bigger

The Aimbot tab doesn't fit in 720 x 480, and `imgui.ini` remembers that size. The window now has a minimum size based on
the font, which the SDK scales with the resolution: about 765 x 665 at 1080p and 990 x 760 at 1440p. It can
be made larger, but not smaller than that. If the bigger window would hang off the screen (it would from the saved
position, 1708,348), it is moved back in, once per launch.

## Left in place, and why

- Game-thread code, as the spec says, even where nothing reads its data now: `UpdateNudge`, the traces, the react log,
  `UpdateActorTypeCheck` (never does anything now), the key states.
- The drawn-box and skeleton counters. They sit inside the ESP drawing code.
- `BoneFailName`: unused in the mod now, but `tools/headbone` compiles `BoneRead.cpp` and uses it.
- The probe window and its own dump button. It can't be opened.
- The game-thread message "can't start: pick two different look names". It can't come up without the pickers.

## Checked outside the game

- A script compared every function in `AimAssist.cpp`, `Spin.cpp` and `Ui.cpp` with `tracers`. Only drawing and text
  functions changed.
- The real tab code ran in a small test program with the SDK's ImGui build, starting from a saved 720 x 480 window, both
  mid-screen and near the edge (1708,348 at 1440p), at 720p, 1080p, 1440p and 4K, UI scale 1.0, with and without a two-line message. No tab scrolls, the status bar fits, and the window stays on screen.
  Moving the mouse down each tab gave no ID conflicts. It used Arial instead of the SDK's Roboto, and stand-ins for the
  Spin checkbox and the game data.

## Untested

Everything in the game: the look, the tooltips, which messages show when, and that every feature still behaves the same.

## Test steps (offline)

It is installed. Rollback: copy `Retail\mods\AimAssist.dll.bak-tracers` over `AimAssist.dll` with the game closed.

1. Fresh launch, load a mission. Tick Aimbot, close the menu, move the mouse sideways, hold right mouse near an NPC. It
   locks, with nothing to pick.
2. Press End while locked. It lets go, and the menu shows Aimbot off.
3. Tick Aimbot again, lock, let go, open the menu. No message under the toggle.
4. Aimbot sliders, one at a time with a new press after each change: FOV (small: far NPCs aren't picked), Range, Aim
   offset up, Lock speed, Strength, Lead (on a walking NPC), Retarget delay. Untick Use head bone, then try Head height.
5. Untick Hard lock: your mouse moves the view while locked. Untick Auto switch: one target per press.
6. ESP on: Tracers, Max distance, Box colour. Then Skeleton ESP: Colour, Thickness, Range. Untick ESP: the rest of the tab
   goes grey.
7. Spin on: no text beside it while 47 spins. Spin speed works, and is grey with Spin off.
8. Tick ESP on, then change Tracers. On the Misc tab, tick Spin and change Spin speed, accent colour, opacity and UI
   scale. Restart from there: the menu opens on Misc and all of those settings come back. The aimbot and other ESP settings reset on every launch, as before.
9. Hover over controls on every tab. Tooltips show, and no ImGui "conflicting ID" popup appears.
10. Press Reset UI settings (UI scale 1.0). The whole window is on screen and no tab has a scroll bar.
11. F11 hides everything, and Insert opens and closes the menu.
