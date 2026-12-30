# Active track: implementation notes

2026-12-29. Spec: `docs/specs/active-track.md`. For Agent 2: `git diff b24ee01..0b7203c -- Mods tools`.
**Built and tested off the game. Not installed, never run in the game. Agent 2 should review it before install.**

## Summary

- Picker **Active track** under Tracers: Off (default), Aimed, Everyone. Saved as `active_track` under `[esp]`. Greyed without ESP or Tracers.
- "Open" is one game ray from the camera to the head joint, plus our own check whether another NPC's body is on that line.
- No SDK change, no new hook, no write to game memory.
- **Before using it: set the Box colour to white, at every start.** Box colour and "Colour hidden" are both red by default, so "hidden" and "not known" look the same. The box colour isn't saved, as before, so it is red again after a restart. The same goes for ESP and Max distance.

## The rule for "open"

**Ray layer 13, `ACTOR_VISIBILITY`** (what the game's own NPCs see by, going by its name). From the three recordings, 146,908 head rays:

| Rule in the spec | How | Met? |
|---|---|---|
| Walls and solid objects: hidden | the ray | yes. Of the heads layer 13 calls clear, layer 5 is blocked for only 57, all by loose items |
| Glass: open | the ray goes through what the game calls transparent | very likely. 636 rays were clear on layer 13 where layer 3 (`HERO_FIRE`) stopped at `STATIC_TRANSPARENT`. That these were panes of glass isn't known |
| Another NPC in the way: hidden | **the ray misses this rule**, people don't stop it. So we test the line against every other NPC's body ourselves | mostly, see below |
| Head or ray can't be read: box colour | no result is stored as "unknown" | yes |

`HERO_FIRE` does stop at people, but at a far too wide shape: 4,168 of 5,611 such hits had nobody's body on the line. It would also stop at glass.

**The body check.** A body is a capsule from the feet to the head joint, radius 0.25 m. The line ends 0.25 m before the head, so somebody right behind isn't in the way. An NPC whose own head can't be read counts as standing (1.65 m), which can only make a line "hidden".
Measured with the shipped rule against the recorded skeletons, on 36,258 heads the ray calls clear:

| | Rule says hidden | Rule says open |
|---|---|---|
| A body covers the head | 905 | **51 wrong** (5% of the covered) |
| Nobody covers it | **452 wrong** (1.3% of the clear) | 34,850 |

The limb widths in that comparison are my estimate, so both wrong numbers are estimates too.

**What it gets wrong or can't know:**

- **Something without an entity can show "open" wrongly.** The game's ray answers "nothing hit" when the nearest thing it meets has no entity, or lies at the very end of the ray. We can't tell that from a clear line. It is the one known way to show "open" where the spec says never to guess.
- **The black planter** (entry 89) is still unproven. It may be such a thing, or the ray may go through it. The log then says "open" there.
- Too much "hidden" is possible far away: two NPCs marked as visible in the recordings, at about 45 m, are blocked on every layer.
- 47's own body doesn't block. If 47 covers the head on screen, the line can still say open.
- Bodies, carried or lying, and crowd people who aren't in the game's actor list don't block.
- Loose items and weapons don't block.
- NPCs outside the ESP's distance don't block.
- One point only, the head joint. A head that is half covered is one or the other. The chams show both halves.

## How it works

- `SightTracker` (new) runs on the game's thread, in the play-mode update, between collecting the NPCs and handing them to the drawing. The aimbot has already run.
- It uses the recorder's `RayCaster`, the same file, compiled into both mods.
- Results are kept by the game's runtime id. The list is rebuilt every update from the NPCs that are there, so who dies, leaves or is no longer locked drops out.
- After a level change: no rays until the level plays and 15 updates have passed, as the chams.
- The drawing thread gets copies of plain values under the lock that was already there. No ray is cast under it.
- The locked NPC has a line also beyond the nearest 100, drawn last. Only within the ESP's Max distance: the aimbot can lock farther, and then there is no line, as today. In Everyone it is three lines, one pixel apart.
- The lines take the colour from the chams and the opacity from the box colour. The chams' opacity can be 0, and then the line would be gone.
- "Reset UI settings" puts it on Off, like the tracers.

## The ray budget

**One ray: 2.2 to 2.8 microseconds on average, 99% under 6.2, worst 15.3.** Measured in the game by the recorder, with finding out what was hit, which this doesn't do.

| | Rays per update | Cost per update |
|---|---|---|
| Off | 0 | about 0.001 ms with ESP on |
| Aimed | 1 | under 0.02 ms |
| Everyone, 101 NPCs, 60 fps | 21 | **about 0.2 ms** of 16.7: 0.05 for the rays, 0.14 for ours (reading heads, the body check) |
| The same at 165 fps | 9 | about 0.08 ms of 6 |
| First update after a pause or a long frame | 101 | about 0.9 ms, once |

- The locked NPC is asked every update. The others in turn, the oldest result first, each within 85 ms and a frame. Tested at 30, 60 and 165 fps.
- Our 0.14 ms is from the lab, with 131 people packed shoulder to shoulder. A real crowd should cost less. Real memory is slower than the lab's.
- With `timing = true` under `[perf]` in `aimassist.ini` the log has a line "- active track" every 10 seconds.

## The log

When what decides the locked NPC's colour changes, at most twice a second:

`[Track] locked NPC 41: the level is in the way, layer 1, 8.3 m`

The reason is "open", "the level is in the way", "somebody is in the way" or "the head can't be read". So if the planter or a fence looks wrong, the log tells which part was wrong. `[Track] rays: ok` comes once, or the reason why not.

## Tests

- **`build-aim.bat`:** BUILD OK. Only the two known warnings (Rust `binrw`, `/Ob1` with `/Ob2`).
- **Lab:** 58 of 58 passed at `0b7203c`, 53 before.
- **Five new scenes** (`scene-track-aimed`, `-everyone`, `-crowd`, `-level`, `-off`, 60 checks) run the real `AimAssist.dll` with a made-up ray at the game's own address: wall, glass, low cover, somebody standing, sitting or right behind, unreadable heads, death, lock change, pause, level change, no collision manager, unknown ray function, the refresh time, the number of rays, `Release`.
- **`mod-menu`,** 78 checks, 66 before: the picker, the ini, bad ini values, a saved picker that works without opening the menu.
- **Preview:** builds, control test 168,251 checks, 165,176 before, 0 failed. New: "Everyone" fits at the smallest UI scale.
- **Planted mistakes:** 22 new ones, all caught. Two weren't at first, the scenes were too easy. The 9 old ones in the ray code are still caught. The other 119 weren't run again, only checked that they still fit the source.
- **Found on the way and fixed:** after ESP off and on again, a line could show its old colour for up to 0.1 s.
- **Off costs about 1 microsecond a frame,** near the noise. Benchmark, game thread, before this work and now: everything off 5.9 to 7.2 and 6.4 to 7.4, boxes and tracers 20.5 to 20.7 and 21.2 to 22.2. It draws the same lines.
- **Imports:** one new function from `ZHMModSDK.dll`, `Globals::CollisionManager`. The installed SDK (`2EB67B7A`) has all 99.
- The lab can now also build a base commit that needs the recorder's files.

## Self-check

| | |
|---|---|
| Null checks | collision manager (both pointers), its function table and the ray's address are compared **before every update's rays**, not once. Also checked: scene module, scene context, camera, camera position finite, the NPC's pointers (by `CollectActors`, before) |
| Loop bounds | at most 101 tracked, 500 NPCs, fixed arrays. A `static_assert` ties 101 to the tracer limit |
| Pointers over frames | none. The NPC address is used as a number within the update that collected it |
| Allocations per frame | none. The log may, when it writes a line |
| Writes to game memory | none. The ray writes into our own buffer. The last hit's references are given back after the last ray of the update |
| Threads | rays on the game's thread only. The picker reaches it as one atomic. Nothing of the game is called in the clear hook or on unload. The menu is drawn on the window's thread and the lines on the present thread, although `AimAssist.h` calls `m_Ui` "render thread only". So the lines read the picker and the chams' two colours without a lock, as they did the Tracers switch: at worst one frame in a mixed colour while a colour is dragged |
| A fault inside the ray | not caught, as in the recorder. It would take the game down |
| Online features | none |
| Files | `Mods/AimAssist/CMakeLists.txt`, `Src/{SightTracker,AimAssist,Menu,MenuWidgets,Perf,Ui}.*`, `tools/{lab,menu-preview,perf,recorder}/*`, this file, `PROJECT.md`. `Mods/Recorder` is unchanged |

**For Agent 2, look here first:** `SightTracker::Update` (order of the checks, and when `Release` runs), `Select`, `IsThroughBody`, and `UpdateEspFrame`.

## Untested

- Everything in the game. Rays have only ever run in the `Recorder` mod there.
- Glass, fences and the black planter, on this layer.
- The cost in the game.
- Rays from `AimAssist` and `Recorder` in the same frame. Each has its own buffer, and both run one after the other on the game's thread.
- How the thicker line looks at 4K.

## Install (Agent 0, on the user's word, after Agent 2)

New DLL: `C:\Users\superCookie\projects\hitman-aim\menu-builds\5ce2e257\AimAssist.dll`
SHA-256: `5CE2E257D081639699352C96F07F1146B3FF73E7E4A68ABB0245CA691DA2E85D`
Source: `Mods` at `0b7203c`. Only this file changes. Keep the installed `ZHMModSDK.dll` and `Recorder.dll`.

Game closed, in one PowerShell window:

```powershell
$r = "C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail"
Copy-Item "$r\mods\AimAssist.dll" "$r\mods\AimAssist.dll.bak-activetrack"
Copy-Item "$r\mods\aimassist.ini" "$r\mods\aimassist.ini.bak-activetrack"
Copy-Item "C:\Users\superCookie\projects\hitman-aim\menu-builds\5ce2e257\AimAssist.dll" "$r\mods\AimAssist.dll"
(Get-FileHash "$r\mods\AimAssist.dll").Hash   # has to be the SHA-256 above
```

**Rollback,** game closed. The first hash is what is installed today, `0D40BF82...6013`:

```powershell
$r = "C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail"
(Get-FileHash "$r\mods\AimAssist.dll.bak-activetrack").Hash
Copy-Item "$r\mods\AimAssist.dll.bak-activetrack" "$r\mods\AimAssist.dll"
Copy-Item "$r\mods\aimassist.ini.bak-activetrack" "$r\mods\aimassist.ini"
```

## In-game test (under 5 minutes)

Offline, a mission you know with a crowd, glass and the black planter. No Elusive Target. **If anything is odd, close the game (Alt+F4) and say at which step.**

| | Do | Should happen |
|---|---|---|
| 0 | Visuals page: ESP and Tracers on, **Box colour to white**, Max distance to 150, Chams on. Active track on **Aimed**. Aimbot on | all lines white |
| 1 | Lock an NPC in the open | his line is green, all others stay white |
| 2 | Keep the lock while he goes behind a wall, or step behind one yourself | red, without a delay you notice |
| 3 | The same with only an arm showing | red |
| 4 | Lock somebody behind **glass**, a **fence**, the **black planter** and **another person** | write down the colour each time, and whether his head is green or red in the chams. Expected: green, unknown, red, red |
| 5 | Active track on **Everyone**, look at the biggest crowd from far away | right colours, the locked one's line is thicker. **Does it stutter: yes or no** |
| 6 | Pause for a few seconds, go on | the colours are right at once |
| 7 | Restart the mission | lines are white for a moment, then coloured again |
| 8 | Active track **Off** | all lines white |
| 9 | Put it on Everyone, quit, start again, switch ESP on | the picker is still on Everyone. It is greyed until ESP is on, and the box colour is red again |

For Agent 0 afterwards: `HITMAN 3\ZHMModLoader.log`, all lines with `[Track]`. The first should be `[Track] rays: ok`.

**If the planter shows green** and the log says "open" there, the next try is a second ray on layer 3, for clear heads only:

- it hits the level: hidden
- it hits nothing at all: unknown, so the box colour. Layer 3 should at least stop at the NPC
- it hits something transparent, a person or the NPC: open, as now
