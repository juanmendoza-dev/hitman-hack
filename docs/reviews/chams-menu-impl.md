# Chams in the menu: implementation notes

2026-12-29. Task: `docs/handoff-prompts/agent-1-chams-menu.md`. For Agent 2: `git diff bd44d64..chams-menu-work -M -- Mods tools`.
**Built and tested off the game. Not installed, never run in the game. Agent 2 should review it before install.**

## Summary

- Chams are part of `AimAssist`: a switch, "Colour seen" and "Colour hidden" on the Visuals page. The figure follows them. F2 and Num + still work, and the switch follows the keys.
- The `GlowProbe` mod is gone. Its files moved with `git mv`, its tests now run on the real `AimAssist.dll`.
- Off at every start. The two colours are saved.
- The split is drawn as before: same hook, same three drawings, same checks before hooking.
- **Found on the way and fixed:** reloading AimAssist in the mod menu used the deleted plugin object. That bug is in the installed build too, see "Unload and reload".
- **Open: the SDK's mod list.** See the next part.

## Needs an OK: one line in the SDK clone

`CMakeLists.txt` in the SDK clone lists `GlowProbe`. With its folder gone, `build-aim.bat` stops while configuring. The task says to ask before an SDK change, so **the clone is untouched and this branch isn't landed.**

What I'd change: skip `GlowProbe` when its folder isn't there. The worktree `hitman hacks-ui-alt` still has the folder and builds with the same clone, so removing the name would drop the mod there. Then commit it in the clone, never push it, and make `sdk/aimassist.patch` new.

Until then the build was checked with a scratch folder: this branch's `Mods`, plus the old `Mods/GlowProbe` only so that the list is satisfied.

## How the switch works

- **The menu and the keys only say what is wanted.** The game's thread compares that with what is on and does the work in its next update. The menu never calls a setter, MinHook or anything of the game.
- A click in the pause or while loading waits. After a quarter of a second the note says "waiting for the game to go on".
- A key press while the level isn't ready is not kept, as before: "The level isn't ready yet, press again in a moment".
- If switching on fails, the switch goes back and the note has the reason. The next click tries again.

## Colours

- Ini: section `chams`, `seen_r`, `seen_g`, `seen_b`, `seen_a`, `hidden_r`, `hidden_g`, `hidden_b`, `hidden_a`, each 0 to 1. Saved on release.
- What isn't a number becomes the default, what is out of range the nearest limit. Defaults: green and red.
- While chams are on, a new colour is written in the next update: two values, only of the type that changed. The same colour again writes nothing.
- If the game changed a colour meanwhile, it isn't written over. The yellow line at the top says so, as before.
- "Reset UI settings" leaves them alone, like the box and skeleton colours.

**Opacity: the game uses it**, so both pickers have it. SEEN in the exe: the colours are copied with all four parts (`0x13A3060`), `DrawInstinct` passes four on (`0x1341C2C` to `0x1341D81`), and the shader multiplies by the fourth. Not seen in the game.
One catch: the hidden colour is drawn over the whole body first. With less opacity on "Colour seen" the hidden colour shows through, not the world. The row's tooltip says so.

## The cases from the task

| Case | What happens | How it was checked |
|---|---|---|
| Mission restart, save load, main menu | the level is cleared: drawing stops at once, switch and chams go off | tested as a cleared level |
| Loading screen | nothing is read. A click waits until the new level has settled for 15 updates | tested |
| Pause | the picture stays as it is. Switch and colours wait. A key pressed in the pause isn't seen, as before | tested, the key by reading |
| Cutscene | the drawing goes on. Whether the game's play updates do isn't known: if not, it is like the pause | by reading |
| NPC death | the glow comes off in the next update | tested, old checks |
| Holding Instinct | not changed by this task | old checks |
| Wrong game build | rows greyed, "unavailable: another game build", nothing hooked | tested |
| The game's calls or setters aren't the known ones | the same, with that reason | tested |
| Hook fails, at start or on a click | "not working, tick to try again: ...", nothing is painted, the next click tries again | tested, both |
| Another mod has hooked the drawing | refused, its hook is left alone | tested |
| Menu closed | chams keep working | tested |
| Level cleared from another thread during switch-on | the game's own drawing only, off in the next level | tested |

**F11** hides the SDK's drawing: menu, boxes, and our line at the top. The chams stay visible and the keys work. The same as today.

## Every write to the game

No new kind of write. Only "when" changed for number 2.

| | What | When |
|---|---|---|
| 1 | glow type on NPC models, by the game's own calls | on, off, new NPCs, deaths |
| 2 | colours, width, speed and reach of types 23, 24 and 29, by the game's own setters | on and off. **New:** only the body and edge colour of type 24 or 29 when a colour changes while on |
| 3 | node `+0x61` of our NPCs and their parts, put back within the same call | every picture, in the hook |
| 4 | 5 bytes at `0x133FF40` | while on |

Before hooking: the build, the first 29 bytes, the one caller, no foreign hook. Unchanged.

The hook is created when the mod loads and only switched on with the chams, like `Spin` since the hook fix. If that fails, the next click creates it.

## Unload and reload

The DLL stays in memory after an unload, because the hooks pin it. So a new build always needs a game restart.

| | Hook | Types on NPCs | Colours |
|---|---|---|---|
| Unload, chams off | not on | none | the game's |
| Unload, chams on | comes out | ours stay until the level is loaded again | the same |
| Reload in the same level | the same one is used, no second | chams start off. NPCs from before still have our type and keep glowing | on and off works, but ours from before count as the game's and stay |
| Next level | normal | normal | normal |

Why nothing is put back on unload: that isn't the game's thread, and the level may be gone. The log has a warning.

**The bug:** the SDK makes the plugin object once and keeps a pointer to it in the DLL. The DLL now stays loaded, so after a reload the SDK got the deleted object. Since the hook fix this hits every reload, chams or not. `~AimAssist` now clears the pointer.

## Tests

- **Build:** BUILD OK with the real SDK, from the scratch folder. Only the two known warnings (Rust `binrw`, `/Ob1` with `/Ob2`).
- **Lab:** 53 of 53 passed at `60836df`, the source of the DLL below.
- **`glow`,** 212 checks, 155 before, none dropped: `AimAssist.dll` on the game's own exe code in a made-up level. Run once more on the very DLL below. New: the real menu's switch and picker, the pause, loading, a hook that fails, live colours, reload.
- **`mod-menu`,** 66 checks, 54 before: switch and colours, the ini on release, bad ini values.
- **Preview:** builds, control test 165,176 checks, 0 failed. New state "chams" with waiting, failed and wrong build.
- **Planted mistakes:** 20 in the chams code, all caught. One wasn't at first: two checks did the same job. One is removed.
- **Coverage** now measures this suite too: 251 of 253 lines of `ChamsSwitch.cpp` run. The other two are colours that can't be written halfway through switching on.
- **Imports:** all 98 functions it takes from `ZHMModSDK.dll` are in the installed one (`2EB67B7A`). They are the same 98 as in the installed `AimAssist.dll`.

## Cost

- **Chams off: about 5 microseconds more per frame on the game thread** than AimAssist alone before (2.0 to 7.3 in the lab). It is Windows' answer to "is F2 or Num + down", asked twice. With that taken out the lab measures 2.3 against 2.2, so nothing else was added.
- `GlowProbe` asks the same two questions in the game today. With both mods installed, the sum should stay as it is.
- Drawing thread: no difference. Boxes, skeletons and tracers draw the same lines.
- **Chams on:** the drawing wasn't changed. In the lab 0.06 ms of processor time for a picture with 736 shapes. The graphics card isn't measured.

## Untested

- Everything in the game. The version this is based on (`b99cd929`, 62 NPCs) has never run there either.
- How a colour with less opacity looks.
- The cost on the graphics card in a crowd.
- This hook next to the ones of Spin in the real game. All three share one MinHook. In the lab Recoil's hooks were on beside ours, Spin's can't be made there.
- Unload and reload with the SDK's real mod loader. The test follows its order of steps.

## Self-check

| | |
|---|---|
| Null checks | the reasons are checked before use, the notes are never null. The rest as in `chams-polish-impl.md` |
| Loop bounds | fixed sizes only in the new code |
| Pointers over frames | none to game objects. The settings are looked up for every write |
| Allocations per frame | none. Saving allocates, on release only. The log may, every 2 seconds while on |
| Threads | menu (drawing thread) to game thread: atomics, and one lock held for a copy of 8 numbers. No game call under it. A cleared level pauses the drawing from any thread |
| Online features | none |
| Files | `Mods/AimAssist/Src/*`, `Mods/GlowProbe` (gone), `tools/{glow,lab,menu-preview,perf}/*`, `docs/specs/chams.md`, this file, `PROJECT.md` |

**For Agent 2, look here first:** `ChamsSwitch::OnPlayUpdate`, `OnClearScene` and the end of `PutOn` (order of the flags), `GlowLooks::Recolor`, and the first lines of `~AimAssist`.

## Install (Agent 0, on the user's word, after Agent 2)

New DLL: `C:\Users\superCookie\projects\hitman-aim\menu-builds\0d40bf82\AimAssist.dll`
SHA-256: `0D40BF82915DC010C2AC1AC7295D2CD51712E10A05C98C7050276BDEA0406013`
Source: `Mods` at `60836df`. Keep the installed `ZHMModSDK.dll`.

Game closed, all in one PowerShell window.

1. Backup:

```powershell
$r = "C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail"
Copy-Item "$r\mods\AimAssist.dll" "$r\mods\AimAssist.dll.bak-chamsmenu"
Copy-Item "$r\mods\aimassist.ini" "$r\mods\aimassist.ini.bak-chamsmenu"
Copy-Item "$r\mods.ini" "$r\mods.ini.bak-chamsmenu"
```

2. Take the old chams mod out. **Don't skip this:** two mods must never hook the same function.

```powershell
Move-Item "$r\mods\GlowProbe.dll" "$r\mods-disabled\GlowProbe.dll"
(Get-Content "$r\mods.ini") | Where-Object { $_.Trim() -ne "[glowprobe]" } | Set-Content "$r\mods.ini"
Get-Content "$r\mods.ini"   # [aimassist] and [recorder] still there, [glowprobe] gone
```

3. New DLL:

```powershell
Copy-Item "C:\Users\superCookie\projects\hitman-aim\menu-builds\0d40bf82\AimAssist.dll" "$r\mods\AimAssist.dll"
(Get-FileHash "$r\mods\AimAssist.dll").Hash   # has to be the SHA-256 above
```

After the first start `HITMAN 3\ZHMModLoader.log` should have `[Chams] ready, chams are off. Glow calls: ok, colours: ok, drawing: ok`, and no line with `[GlowProbe]`.

**Rollback,** game closed:

```powershell
$r = "C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail"
Copy-Item "$r\mods\AimAssist.dll.bak-chamsmenu" "$r\mods\AimAssist.dll"
Copy-Item "$r\mods\aimassist.ini.bak-chamsmenu" "$r\mods\aimassist.ini"
Copy-Item "$r\mods.ini.bak-chamsmenu" "$r\mods.ini"
Move-Item "$r\mods-disabled\GlowProbe.dll" "$r\mods\GlowProbe.dll"
```

## In-game test (under 5 minutes)

Offline, a mission you know with a crowd, no Elusive Target. Everything in the menu off. **If anything is odd, close the game (Alt+F4) and say at which step.** That goes for a freeze, a flicker of the whole picture, or yellow text at the top.

| | Do | Should happen |
|---|---|---|
| 1 | Insert, Visuals page, switch **Chams** on. Close the menu | NPCs are green where you see them, red where you don't, also through walls |
| 2 | Press **F2** twice, then open the menu | off and on again. The switch in the menu is on |
| 3 | Drag in **Colour hidden**, then in **Colour seen** | NPCs and the figure change while you drag |
| 4 | Turn down the opacity of **Colour hidden** (the bar on the right in the picker) | covered parts get see-through. Write down if nothing changes |
| 5 | Walk into the biggest crowd and turn around quickly. **F2** off and on there | **does it stutter with chams on: yes or no** |
| 6 | Hold **Instinct** for 3 seconds near NPCs. Kill one | colours stay. The dead one loses its glow |
| 7 | Pause the game, open the menu, switch **Chams** off. Then go on | in the pause the row says "waiting for the game to go on". After it they go off |
| 8 | Restart the mission | everybody looks normal and the switch is off. Switch on: they glow again |
| 9 | Aimbot and ESP on for a moment | both work as before |
| 10 | Quit, start again, open the menu | chams are off, both colours are the ones you picked |

Known: security cameras can turn green, and there is static at edges, very likely from the game's upscaling.

For Agent 0 afterwards: `HITMAN 3\ZHMModLoader.log`, all lines with `[Chams]`.
