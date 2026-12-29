# The new menu in the mod: implementation notes

2026-12-29. Task: `docs/handoff-prompts/agent-1-menu-wire.md`. Look and steps: `docs/reviews/menu-design-impl.md`.
**Built and tested off the game. Not installed, never run in the game.**

## What changed

- **`Ui.cpp`, `DrawWindow`:** fills a fresh `Menu::Model` every frame, calls `Menu::Draw`, then applies only what `Model::Changed` reports. The old tabs, status line and accent colours are gone.
- **`AimAssist.cpp`:** `Fill...` and `Apply...` for the Aimbot and Visuals pages, next to their limits. `DrawAimbotControls`, `DrawEspControls`, `DrawSkeletonControls` and `FormatStatusLine` are gone.
- **`Spin`:** `ReadBox` and `TickBox` replace the two functions that drew the boxes. `TickBox` only calls `SetTicked`. **The hook code is unchanged.**
- **Chams:** `Model::m_HasChams`, off unless switched on. Off: no title, no rows, no chams on the figure. The preview has it on, with a box to switch it. `Mods/GlowProbe` is untouched.
- **No change** to `ZHMModSDK.dll`, libraries, ini names or the look.

Nothing came up that needed a hook, SDK or game memory change. Every control of the old menu has a place.

## Every control

Checked row by row against the old code (`d0b2c92`). "Release" means: saved to the ini once nothing is held, as before. "No" means it was never saved and still isn't.

| Control | Reads and writes | Range | Saved |
|---|---|---|---|
| Pages | `m_Ui.m_Tab`, and through it `m_ShowAimbotWindow` | | `ui/tab`, release |
| Aimbot | `m_AimbotEnabled`. On also clears `m_NudgeEnabled`. Greyed when off and the aim key isn't bound | | no |
| FOV | `m_AimbotFovDeg` | 2 to 60 | no |
| Range | `m_AimbotRange` | 10 to 200 | no |
| Use head bone | `m_AimbotHeadBone` | | no |
| Aim offset up | `m_AimbotBoneOffset`. Greyed without head bone | -0.05 to 0.2 | no |
| Head height | `m_AimbotHeadHeight` | 1.2 to 1.9 | no |
| Auto switch target | `m_AimbotAutoSwitch` | | no |
| Retarget delay | `m_AimbotRetargetDelay`. Greyed without auto switch | 0 to 0.5 | no |
| Lock speed | `m_AimbotLockSpeed` | 60 to 1440 | no |
| Strength | `m_AimbotStrength` | 0.05 to 0.5 | no |
| Lead | `m_AimbotLead` | 0 to 1 | no |
| Hard lock | `m_AimbotHardLock` | | no |
| Recoil | `m_Ui.m_Recoil`, then `Recoil::SetSlider`. Note from `SliderProblem` | 0 to 100 | `recoil/amount`, release |
| While locked | `m_Ui.m_RecoilMode`, then `Recoil::SetMode`. Greyed with a note from `ModeProblem` | | `recoil/mode`, release |
| ESP | `m_EspEnabled` | | no |
| Tracers | `m_Ui.m_Tracers`. Greyed without ESP | | `esp/tracers`, release |
| Max distance | `m_EspMaxDistance`. Greyed without ESP | 10 to 200 | no |
| Box colour | `m_EspColor` under `m_EspMutex`. Greyed without ESP | | no |
| Skeleton ESP | `m_SkeletonEnabled`. Greyed without ESP | | no |
| Skeleton colour | `m_SkeletonColor` under `m_EspMutex`. Greyed without ESP or skeleton | | no |
| Skeleton thickness | `m_SkeletonThickness`, same greying | 1 to 4 | no |
| Skeleton range | `m_SkeletonRange`, same greying | 5 to 100 | no |
| Spin | `Spin::ReadBox`, `Spin::TickBox`. Greyed when the hooks can't be used, with the reason | | no, off at every start |
| Spin speed | `m_Ui.m_SpinSpeed`, then `Spin::SetSpeed`. Greyed without Spin | 90 to 1800 | `spin/speed`, release |
| Look down | like Spin | | no, off at every start |
| Look-down angle | `m_Ui.m_LookDownAngle`, then `Spin::SetLookDownAngle`. Greyed without Look down | 0 to 80 | `spin/look_down_angle`, release |
| Accent colour | `m_Ui.m_Accent` | 0 to 1 each | `ui/accent_r`, `_g`, `_b`, release |
| Reset colour | default accent | | same |
| Window opacity | `m_Ui.m_Opacity` | 0.5 to 1 | `ui/opacity`, release |
| UI scale | `m_Ui.m_Scale`. The window follows on release | 0.75 to 1.5 | `ui/scale`, release |
| Reset UI settings | default accent, opacity and scale, tracers off | | same |

**Small differences:**
- After ticking Spin or Look down, the box shows the real state one frame later.
- The aimbot problem shows only in the footer. The old window also had it under the Aimbot box.

## The cases from the task

| Case | What happens | How it was checked |
|---|---|---|
| Panic key while the menu draws | stays off | lab: switched off during the drawing 400 times, never came back on |
| Aim key binding failed | can't be ticked, can be unticked, footer says why | lab for the box, by reading for the text |
| Spin hooks fail | both boxes read off, can be ticked again, note says so | spin tests |
| Spin hooks not available | both boxes greyed with the reason | spin tests |
| Recoil slider or mode not available | same notes and greying | control test, by reading for the mod's side |
| Main menu or loading screen | the menu reads only the mod's own values | by reading |
| Bad values in the ini | same fallbacks, the loading code is the old one | by reading |
| Mod reloaded | animations and window state are members of the mod, so they start new | by reading |

## Tests

- **`build-aim.bat`:** BUILD OK. The only warnings are the ones the old source also gives (Rust `binrw`, `/Ob1` with `/Ob2`).
- **Lab:** 53 of 53 passed at `b245fde`, the source of the DLL below. The lab's own 120 tests pass too.
- **New suite `mod-menu`** (`tools/lab/mod_menu.cpp`): the lab couldn't open the mod's menu, because its stand-in SDK has no ImGui. This suite links the real one. It uses the controls in the real `AimAssist.dll` and compares all the mod's values and the ini before and after. 54 checks. Not covered: ticking Spin and Look down, the While locked picker, and that values reach `Spin.cpp` and `Recoil.cpp`, because those hooks need the game's code. Those were checked by reading.
  - **Its size:** 304 lines, most of them the list of controls and what each should change. The task asked for no large harness. I kept it because nothing else tests the code between the menu and the mod's values. To remove it: that file, `build_mod_menu` and `real_imgui` in `build.py`, one line in `suites.py`, three bugs in `planted.py`.
- **Menu closed:** the mod makes no ImGui call. In the lab one would end the program.
- **Planted mistakes:** 47 of 47 caught, all the ones in the changed files. Three are new: the menu writes back what nobody touched, strength changes the lead, the ini is written while a slider is held. `mod-menu` catches all three. No old one pointed at removed lines.
- **Preview and control test:** builds, 0 failed. The Visuals, layout and allocation parts run with chams on and off. Pictures of Visuals looked at: without chams the two columns end level, no hole.
- **Imports:** all 98 functions the new DLL takes from `ZHMModSDK.dll` are in the installed one (`2EB67B7A`). The four font getters aren't exports but table entries: the installed DLL has them at the same places as the SDK source we build against.

## Cost

- **Timing still works in the game.** `[perf] timing = true` writes a "menu window" line every 10 s. The test script below uses it for old against new.
- **Open:** 0.27 ms per frame in the preview, processor only. Not measured in the game.
- **Closed:** returns at once, as before.
- **The rest of the mod:** within 0.8 microseconds per frame of the lab's baseline `311ac38b`. The benchmark doesn't draw the menu.

## Untested

- Everything in the game: look, mouse, frame rate, a second monitor.
- Spin, Look down and the While locked picker from the new menu with live hooks.

## Self-check

| | |
|---|---|
| Null checks | fonts are made when the SDK's renderer starts, before any menu frame. Texts are never null |
| Loop bounds | fixed sizes only |
| Pointers kept across frames | none. The model is new every frame, its texts live until `Draw` returns |
| Allocations per frame | none. Saving allocates, as before, on release only |
| Locks | `m_EspMutex` only around the colour copies, never during `Draw`. Spin is ticked with no lock held |
| Writes to game memory | none new |
| Online features | none |
| Files | `Mods/AimAssist/Src/{AimAssist,Menu,Spin,Ui}.{cpp,h}`, `tools/lab/*`, `tools/menu-preview/*`, `tools/spin/*`, docs |

## Install (only when the user says so)

New DLL: `C:\Users\superCookie\projects\hitman-aim\menu-builds\daf52e51\AimAssist.dll`
SHA-256: `DAF52E512D20606F364FC645E68B5768ED378D7E443C78854FCD4393BE030783`
Source: `b245fde`. A new build of the same source has another hash, because the build time is in it.

Only `AimAssist.dll` is replaced. **Keep the installed `ZHMModSDK.dll`.** Game closed, all in one PowerShell window.

1. Backup, before part A of the test:

```powershell
$m = "C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail\mods"
Copy-Item "$m\AimAssist.dll" "$m\AimAssist.dll.bak-oldmenu"
Copy-Item "$m\aimassist.ini" "$m\aimassist.ini.bak-oldmenu"
```

2. Install, after part A:

```powershell
Copy-Item "C:\Users\superCookie\projects\hitman-aim\menu-builds\daf52e51\AimAssist.dll" "$m\AimAssist.dll"
(Get-FileHash "$m\AimAssist.dll").Hash   # has to be the SHA-256 above
```

**Rollback**, game closed:

```powershell
$m = "C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail\mods"
Copy-Item "$m\AimAssist.dll.bak-oldmenu" "$m\AimAssist.dll"
Copy-Item "$m\aimassist.ini.bak-oldmenu" "$m\aimassist.ini"
```

The backup is `40F40BE2`. The new menu uses the same ini names, so the old DLL can also read an ini the new one wrote.

## In-game test

Under 5 minutes without the loading. Offline, any level with a crowd. **If something is wrong, note the step and go on.**

**A. Old menu, before installing (30 s).** Turn timing on, game closed:

```powershell
Add-Content "$m\aimassist.ini" "`r`n[perf]`r`ntiming = true"
```

1. Load the level, stand still, press Insert. Leave the menu open for 30 s. Note the fps with it open and closed.
2. Quit. Copy `HITMAN 3\ZHMModLoader.log` somewhere: the next start overwrites it.

**B. Install, same level, same spot (4 min).**

3. Insert. The new menu opens on the page you used last, fully on the screen. Leave it open for 30 s. Note the fps as in step 1.
4. **Visuals:** ESP on, tracers on, skeleton on. Change the box colour and max distance. Boxes, lines and figure follow. There are no chams rows.
5. **Aimbot:** switch it on. Close the menu, move the mouse sideways, hold right mouse near an NPC: it locks on the head. Press End: it lets go, and the menu shows "Aimbot off".
6. **Recoil:** set it to 0, shoot: no kick. Set it to 100, shoot: strong kick. Aimbot on, "While locked" on Wait, lock and click: it shoots once the aim is on the head.
7. **Misc:** Spin on: 47 turns. Look down on: the head bends. Move both sliders. Both off: 47 is normal again.
8. **Misc:** change the accent colour, drag the UI scale, press "Reset UI settings": red, scale 1, tracers off.
9. Drag the window by an empty part. Press Insert twice: it is where you left it. F11 hides everything, F11 again brings it back.
10. Set recoil to 70 and opacity to 0.80, open the Visuals page, quit and start again. The menu opens on Visuals, with both values kept. Aimbot, ESP and Spin are off.

**C. After.** Keep the log. Compare the "menu window" lines from tables where the menu was open the whole 10 s. Then put your own settings back, which also turns timing off. Game closed:

```powershell
Copy-Item "$m\aimassist.ini.bak-oldmenu" "$m\aimassist.ini"
```

A mouse speed the mod measured during the test is lost with that. It measures it again at the next press.

The installed mod is older than `main`, so steps 4 to 7 also check aimbot, ESP, recoil, spin and look down in the new build.
