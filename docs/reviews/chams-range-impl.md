# Chams range: implementation notes

2026-12-30. Spec: `docs/specs/chams-range.md`. Code: `git diff 0fbcb24..5cb9d2b -- Mods tools`.
**Built and tested off the game. Not installed, never run in the game.**

## Summary

- Slider **Range** under Chams on the Visuals page: 5 to 100 m, 100 m by default. Grey while chams are off.
- Saved as `range` under `[chams]` in `aimassist.ini`. "Reset UI settings" puts it back to 100 m.
- No new hook, no new game call, no new kind of write to game memory. So no Agent 2 review, as agreed.
- **The menu window is 2 font sizes taller** (33 instead of 31, 1156 x 561 at 1080p). The Visuals page had no room for one more row.

## How it works

- The slider only stores a number. The game's thread reads it in its next update and compares every NPC's distance from the camera with it, as it did with the fixed 100 m.
- **The 5 m of slack are the same at every range.** At 20 m an NPC gets its colours at 20 m and loses them past 25 m. At 5 m it keeps them to 10 m.
- It doesn't look at ESP or Max distance. Active track doesn't look at it.
- In a pause nothing happens, the new range counts when the game goes on. As with the colours.
- `skeleton_range` was no example for saving: the skeleton's range isn't saved at all. The saving follows the chams colours: written once, when the slider is let go.

## How often the slider calls the game

**Once per NPC that crosses the edge, not once per step of the slider.** They are the two calls that switching chams on and off already makes.

| Slider | Calls into the game (lab, 49 NPCs) |
|---|---|
| Held still, or moved while chams are off | 0 |
| From 100 to 20 m in one jump | 22, all in the next update: one for each NPC past 25 m |
| Dragged from 100 to 5 m, 1 m per update | 48, spread over the drag |
| Back up to 100 m | 48 |

One NPC gets one call per update at most. The worst case is as many calls as switching chams off makes. The hook isn't touched, so the short hitch of on and off doesn't come with it.

## The spec's two checks

- **No false warning with one or no NPC in range.** Nothing had to change. The game calls its glow drawing for the view also when nothing of ours is in it: read in the exe (`0x11E6E63`, the condition is a flag of the view), and the log of 2026-12-30 has it with 0 NPCs. Each call clears an old problem. Tested with nobody, with one, with an empty list in both forms, and with a crowd's "too many shapes" that has to go when the range gets shorter.
- **The log: this needed a fix.** An NPC that we leave alone because the game has its own glow on it was logged again each time it came into range. Now it is logged once, until the reason changes. Last night's log has no such NPC, so it is rare.

New in the log: the line of every 2 seconds starts with the range, `[Chams] range 20 m, NPCs: 27 in range, ...`.

## What to expect for the frame rate

Not measured, that is what the test is for. It may be less than hoped:

- The number of extra drawings only falls from 3 to 2 when 31 or fewer coloured NPCs are in view, and to 0 when there are none. The rest of the gain is that fewer bodies are drawn.
- From the log of 2026-12-30, at 100 m: the slowest picture in 2 seconds took the drawing thread 4.6 ms on average with more than 62 NPCs in view, 3.6 ms with 32 to 62 and 2.1 ms with 1 to 31. That is the processor's side, and the slowest pictures only. The graphics card's side isn't in the log.

## Tests

- **`build-aim.bat`:** BUILD OK. Only the two known warnings (Rust `binrw`, `/Ob1` with `/Ob2`).
- **Lab:** 58 of 58 passed at `5cb9d2b`. The `glow` test also passes on the built DLL itself.
- **Imports:** the same 99 functions from `ZHMModSDK.dll`, the installed one has them all.
- **Speed, against the code before this:** the same but for one row, boxes 21.7 to 24.3 microseconds a frame. The row with boxes and tracers didn't change (22.0 and 22.1), and boxes took 22.1 in the run before, so I take it for noise. Chams aren't in this benchmark.
- **New checks:** 30 in `glow` (the real DLL on the game's own code), 21 in `mod-menu`, and the slider in the menu test. That the page fits is tested at five screen sizes, the slider itself at one.
- **Planted mistakes:** 8 new ones, all caught. The 150 older ones weren't run again, but for one. All still fit the source.
- **Not tested:** anything in the game.

## Self-check

| | |
|---|---|
| Null checks | no new pointer |
| Values | the ini and the slider are limited to 5 to 100 m. Text or a NaN gives 100 m |
| Threads | one atomic number from the menu to the game's thread |
| Allocations per frame | none |
| Online features | none |
| Files | `Mods/AimAssist/Src/{AimAssist,Chams,ChamsSwitch,Menu,Ui}.{h,cpp}`, `tools/glow/scene.cpp`, `tools/lab/{mod_menu.cpp,planted.py,suites.py}`, `tools/menu-preview/{fake_game.h,menu_test.cpp}`, this file, `PROJECT.md` |

## Install (Agent 0, on the user's word)

New DLL: `C:\Users\superCookie\projects\hitman-aim\menu-builds\e1d49007\AimAssist.dll`
SHA-256: `E1D490078403EA4A0574F6AFDBAF9E04B360F715F9C95516F1F411EB2FA8040F`
Source: `Mods` at `fcb8979`. Only this file changes. Keep the installed `ZHMModSDK.dll` and `Recorder.dll`.

Game closed, in one PowerShell window, **once only** (a second run would write the new DLL over the backup):

```powershell
$r = "C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail"
Copy-Item "$r\mods\AimAssist.dll" "$r\mods\AimAssist.dll.bak-chamsrange"
Copy-Item "$r\mods\aimassist.ini" "$r\mods\aimassist.ini.bak-chamsrange"
Copy-Item "C:\Users\superCookie\projects\hitman-aim\menu-builds\e1d49007\AimAssist.dll" "$r\mods\AimAssist.dll"
(Get-FileHash "$r\mods\AimAssist.dll").Hash   # has to be the SHA-256 above
```

**Rollback,** game closed. The first hash is what is installed today, `5CE2E257...E85D`:

```powershell
$r = "C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail"
(Get-FileHash "$r\mods\AimAssist.dll.bak-chamsrange").Hash
Copy-Item "$r\mods\AimAssist.dll.bak-chamsrange" "$r\mods\AimAssist.dll"
Copy-Item "$r\mods\aimassist.ini.bak-chamsrange" "$r\mods\aimassist.ini"
```

## In-game test (under 5 minutes)

Offline, a mission with a big crowd. No Elusive Target. No frame limit and no V-Sync, or the three numbers will be the same.
**If anything is odd, close the game (Alt+F4) and say at which step.**

Stand still where many people are in view, near and far. Menu open on Visuals, ESP off. **The fps is at the bottom of the menu.** Wait 5 seconds before each reading and don't move the camera between steps 1 and 3.

| | Do | Should happen |
|---|---|---|
| 1 | Chams on, Range 100 m | looks as before. **Write down the fps** |
| 2 | Range to 20 m | at once only the near people are coloured, the others look normal. Up to about 25 m they keep their colours, that is the slack. **Write down the fps** |
| 3 | Chams off | the slider is grey. **Write down the fps** |
| 4 | Chams on, drag Range from end to end a few times | the colours follow. **Does it stutter: yes or no** |
| 5 | Range 5 m, stand more than 10 m from everybody, then walk right up to one person | nobody is coloured, then only that one. It counts from the camera, which is behind 47, so you have to get close. No yellow text at any time |
| 6 | Range 20 m, quit, start again, F2 in a mission | the range is still 20 m |

For Agent 0 afterwards: `HITMAN 3\ZHMModLoader.log`, the lines `[Chams] range` and the `[Chams] drawing` line after each. "at most ... ms" there is the drawing thread's part at that range.
