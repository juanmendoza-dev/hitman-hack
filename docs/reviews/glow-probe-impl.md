# Chams glow probe: implementation notes

Task: `docs/handoff-prompts/agent-1-glow-probe.md`. For Agent 2: `git diff 0f59452..7868d3e -- Mods/GlowProbe tools/glow sdk .gitignore` in this repo, `56a969a0..ad2601a7` in the SDK clone (three lines in `CMakeLists.txt`).

## Summary

- **What it is:** a separate small mod, `GlowProbe.dll`. A key gives the NPC nearest the crosshair another Instinct glow type. So you can see whether
  that glow shows through walls, and what it looks like. It is a test, not chams.
- **It does nothing until a key is pressed.** Another key puts everything back.
- **It uses the game's own two calls** for this. The game remembers the NPC's old glow itself.
- **Colours and distances can be read and changed too**, with the game's own setters. One key makes the current type bright, one key puts it back.
- **Tested:** the real DLL in a made-up level, on the real game code from the exe copy. 73 checks, 12 planted mistakes, all noticed.
- **Not tested:** the real game. Nothing is installed. Whether anything glows at all is exactly what the probe is for.
- **Next:** Agent 2 reviews it. Then Agent 0 installs it on the user's word, then the test below, under 5 minutes.

## In-game test (user, under 5 minutes)

**Before:** offline, one mission you know, no Elusive Target. In the AimAssist menu, everything unticked. Instinct off, unless a step says so.

| Key | No number pad | Does |
|---|---|---|
| Num + | F2 | next glow type on the NPC at the crosshair: 24, then 23, then 19, then 24 again |
| Num * | Scroll Lock | makes the current type bright: magenta body, green edge, seen to 200 m |
| Num / | Pause | puts the old colours back |
| Num - | Delete | puts all NPCs back |

After the first key there is text at the top: which NPC, which type, how far away, what to press next. The NPC the key would take wears a `+`. A changed one
wears its type number, also behind a wall. The `+` and the number are the probe's own text. **Only the look of the body counts.**

**If anything is odd, stop:** close the game (Alt+F4) and tell Agent 0 at which step. That goes for a freeze, a flicker, something else on the screen changing
colour (fine from step 6 until Num / in step 8), or text that says `DIDN'T TAKE` or `GLOW PROBE OFF`.

| | Do | Look at | Write down |
|---|---|---|---|
| 1 | Stand 5 to 10 m from an NPC in the open. Aim at them, press **Num +** | the number 24 over them. A glow? | glow yes or no, which colour |
| 2 | Press **Num \*** | magenta body, or only a green edge? Head, hair and what they hold too? | body, edge or both. Which parts don't glow |
| 3 | Go behind a wall, so you can't see them | does the glow show **through the wall**? If not, hold Instinct for two seconds | without Instinct: yes or no. With: yes or no |
| 4 | Walk away until about 50 m, the text shows the distance | does it stay? | the distance at which it goes, if it does |
| 5 | Aim at them, **Num +** (type 23), **Num \***. Turn the camera so that 47 stands in front of them | does the glow draw over 47's body? | over 47: yes or no |
| 6 | Aim at them, **Num +** (type 19), **Num \***. Find a spot where a wall hides half of them | do the free half and the hidden half look different? Items you can use may turn magenta too, that is normal | same or different |
| 7 | Bump into the NPC | does the glow stay? | yes or no |
| 8 | Press **Num /**, then **Num -** | the text says `put back: 1, left alone: 0, waiting: 0`. The NPC looks normal | the text, if it is another one |
| 9 | Last: **Num +** on an NPC, then restart the mission | no crash, everybody looks normal | crash yes or no |

- **`left alone` in step 1:** try one other NPC. If it says that again, write down the whole line, with the `Kind` at the end, and stop. That is a result too.
- **Before you judge steps 5 and 6**, check that the number over that NPC is 23 (or 19). All bright types look the same, and a press can land on somebody else.
- "No glow" in step 1 is no answer yet. The level may have no colour or distance for that type. Only "no glow" after step 2 counts.
- Yellow `These settings can hide it` means the same: press Num * first.
- If Num * says `not made bright`, write down the reason and do steps 3 to 9 without it.
- For Agent 0 afterwards: `HITMAN 3\ZHMModLoader.log`, all lines with `[GlowProbe]`. They hold every call, and the level's own colours and distances for
  types 24, 23, 19 and 8.

What the answers mean:

| Seen | Then |
|---|---|
| through the wall without Instinct (3) | the glow route for chams works |
| only with Instinct held (3) | the game leaves out the whole glow step without Instinct. Chams would need to switch that on: a new task |
| not at all, although bright | route D in `docs/research/chams.md`. Only if the log says `done` for that NPC and `is bright now` for the type, otherwise the test didn't happen |
| only an edge (2) | it works, but as an outline, not a filled body |
| free and hidden half differ (6) | one type could show both colours at once |

## Install (Agent 0, after Agent 2 and on the user's word)

Game closed. `R` = `C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail`.

1. Copy `R\mods.ini` to `R\mods.ini.bak-glowprobe`.
2. Copy `C:\Users\superCookie\projects\hitman-aim\glow-builds\b55a3ed2\GlowProbe.dll` to `R\mods\GlowProbe.dll`.
   SHA-256 `b55a3ed2c80534d8bb6d052186c8ee9290b6c4cd2accdb48533a7a617a5ae240`, built from `main` at `9ced610`. It is a copy of that build, because the next
   build overwrites the file in `_build` and has another hash.
3. In `R\mods.ini` add a line `[glowprobe]` right under `[aimassist]`. Not at the very end: the last line, `[boneprobe]`, has no line break after it.
   Leave the other lines and their order alone.
4. Leave `ZHMModSDK.dll`, `AimAssist.dll` and `Recorder.dll` alone. All 11 functions the probe needs from the SDK are in the
   installed `ZHMModSDK.dll`.
5. After the first start, `HITMAN 3\ZHMModLoader.log` should have `[GlowProbe] ready, nothing changed. Glow calls: ok, colours: ok`. With another reason after
   `Glow calls:` the probe stays off. With another reason after `colours:` only the two colour keys are off. Tell Agent 1 in both cases.

**Rollback:** close the game, put `mods.ini.bak-glowprobe` back, delete `R\mods\GlowProbe.dll`. The probe writes no files, and nothing it does is in a save as far
as I know (GUESS: glow types and these settings are set up by the level).

## What happens to the override

| When | What the probe does | What is left in the game |
|---|---|---|
| Num - | calls the game's "take it off" for each, then reads whether it worked | nothing |
| The NPC dies or is knocked out | nothing, they stay in the game's list | the glow stays on the body until Num - |
| The NPC gets another model (clothes taken) | forgets the old model, never touches it again, says so | nothing on the new model |
| The game takes the NPC out of its list | keeps the numbers, touches nothing. After Num - it waits, and puts them back if they return | the glow, if the model is still there |
| The game puts its own override over ours | Num - leaves it alone and says so | the game's |
| The game had its own override first | the probe refuses that NPC | the game's |
| Restart, other level, loading a save | forgets all NPCs, waits for the new level | nothing on NPCs, they are made anew (GUESS). Colours: see below |
| The mod is unloaded | calls nothing, writes a warning in the log | glow and colours stay until the level is loaded again |
| The game closes | the same | nothing |

Colours over a restart: if the new level has its own settings object with its own values, the probe forgets ours. If the object stayed and still has our
values, the text says so, and Num / still puts them back. Both are tested in the made-up level. Which one the game does is unknown.

**Weapons and held items are left out.** They are objects of their own (actor `+0x530`, SEEN `0x15B0B0`). Step 2 shows whether they need extra work.

## Colours and distances: it works through the game's own code

SEEN: read in the 3.300.1.0 exe. GUESS: likely, not proven. Nothing here has run in the game.

- **The way to the live settings object:** `ZRenderGraphManager` (`0x37BC1E0`, pointer at `0x3167278`), first node in its list at `+0x440`, the node's `+0x8`. The
  game's own accessor (`0x1239FC0`) takes the same path. SEEN
- **Checked both ways before each use:** the vtables of manager, node and object, the object's link back to the node, and the game's own object table. If one
  is wrong, nothing is written.
- **Writing:** the setters from the property table `0x1F6D1A0`. I read all 18 that are used: each writes one value and marks the object as changed. SEEN
- **What is written:** the colours are ours. Width, fade speed and vignette are copied from type 8, the target's glow, because that one is known to show. If those
  are zero or broken, the key refuses.
- **Fade speed 0 keeps a glow from ever showing**, whatever its colour. SEEN `0x12AE520`. That is why the bright key sets it too.
- The colours belong to the type. So **everything** with that type changes, not only the NPC. For 19 that includes things you can interact with.

## Every write to the game

| Write | How | Why |
|---|---|---|
| Glow override on an NPC's model | game function `0x11C7A60` (slot 75) | the test itself |
| Taking it off | game function `0x11C7AA0` (slot 76) | putting back |
| Six settings of type 24, 23 or 19 | the game's setters, `0x1313D90` to `0x1313E30`, `0x1313CD0` to `0x1313D70`, `0x13139D0` to `0x1313A70` | only with Num * and Num / |

- No direct write to game memory. No files.
- **The override can be undone fully.** In the test, the model is byte for byte as before, apart from two "changed" marks that the renderer clears, and the
  game's note of the old type. SEEN and run on the game's code
- All of them run in the play-mode update. The game marks the change for the renderer under its own lock (`0x1239DC0`). SEEN. That this is the thread the game
  uses for these calls as well: GUESS
- **One hook, not on a game function of our own choosing:** the SDK's `ClearScene` event, as the recorder uses it. It only leaves a note. The
  probe's update doesn't run while a level is taken down and loaded (`docs/reviews/lab-record-impl.md`, "Review fixes", 4), so it can't count on seeing the stage
  change. Without the note, the numbers of old NPCs could be compared with the new level's.

**Checked right before each call:** game build, the model's vtable (`0x1F5DB58`, `ZLinkedEntity`), both slot addresses, that the actor's reference and pointer agree. For
putting back also: the NPC is in the game's list now, still has the same model, the override is on, and it is our type.

## Tests without the game

`python -I tools\glow\glow_test.py`, about 25 s. It isn't in `run.bat`: the lab files belonged to another task at the time. `--dll <file>` tests a finished build.

- The exe copy is laid into the test process at its own addresses. So the DLL checks the real vtables and property table, and its calls run the
  game's own functions, up to the renderer's list of changed objects.
- The NPCs, their models and the settings object are made up.
- Covered: off until a key, stepping, putting back, two NPCs, the limit of 16, dead NPCs, NPCs that go away, a changed model, a foreign override, a clear with
  a broken NPC list, restart, bright twice, bright refused in 7 ways, wrong build, wrong slots, missing camera, player and scene, unloading.
- Planted mistakes, all noticed: 12. Among them no check for a foreign override, no wait after a clear, no vtable check, NPCs kept after a restart.
- The DLL to install (`b55a3ed2...`) passes the same 73 checks (`--dll`).
- `tools\lab\run.bat`: all 50 passed, on `97c1795`. The one code change after that is in the probe only, which the lab doesn't build.

## Only the game can show

- Whether an NPC's model really is a `ZLinkedEntity`. If not, the probe leaves everyone alone and says
  `its model is of an unknown kind` with the class (`Kind`, the vtable's address in the exe). The log also has the two addresses it compared.
- Whether anything glows, through walls or not, with Instinct off. **Known gap:** the renderer runs this glow step only if one of two switches is on (`0x11E1A46`).
  One looks like "this is the main view" (`view+0xA0`), the other is set from a renderer setting (`0x120CE76`). Neither looks tied to Instinct, but that is a GUESS.
  Step 3 with Instinct held is there for this.
- Whether head, hair and clothes are one model.
- Which colours and distances a level has. The log will say.
- Whether the settings object is where the code says it is. If not: `colours` has a reason, and types can still be stepped.
- What happens over a restart. Step 9, last on purpose.

## Self-check

| | |
|---|---|
| Null checks | game, scene, actor manager, camera, type registry, actor, model, manager, node, settings object, table: each before use. Model and settings are read with a guard, so a bad address gives a refusal, not a crash |
| Game calls | not guarded on purpose: catching a crash inside one could leave the renderer's lock held |
| Loop bounds | NPC list: its count is refused over 500, the size of the game's array. Changed NPCs: 16. Types: 3. Properties: 6 |
| Pointers over frames | none is used. NPC, reference and model address are kept as numbers and only compared. The NPC list lives for one update. The settings object is looked up again for each use |
| Allocations per frame | none of ours: fixed arrays, text through a view. The log allocates, only after a key or an event |
| Threads | the drawing thread only gets a copy, under a lock held for the copy |
| Off | without a key the update reads 8 keys and the loading stage, nothing else |
| Files | `Mods/GlowProbe/*`, `tools/glow/*`, `sdk/aimassist.patch`, `.gitignore`, this file. In the SDK clone only `CMakeLists.txt` |

## Defaults I chose

- After type 19 comes 24 again. Up to 16 NPCs at once. The crosshair takes the nearest NPC within 10 degrees and 100 m, dead ones too.
- Number pad keys, because letters and F5 to F8 are taken. F2, Delete, Scroll Lock and Pause do the same. None of the eight is in the game's key list that I found in the
  exe. That list may not be complete, so look for a second effect at the first press.
- The bright body and edge have different colours on purpose, to tell a filled body from an outline.
- Unloading doesn't put anything back. It happens on another thread than the game's, where these calls aren't safe.

## Entry for PROJECT.md

> 76. 2026-12-28: chams glow probe built, a separate mod (`Mods/GlowProbe`, notes `docs/reviews/glow-probe-impl.md`). Num + gives the NPC at the crosshair glow type 24, 23
> or 19 with the game's own calls, Num - puts NPCs back, Num * makes the type bright, Num / puts the colours back. The way to the live glow settings was found, so colours
> and distances can be changed while playing. BUILD OK, 73 checks on the exe's own code, lab 50 of 50. Not installed, never run in the game. Next: Agent 2 review, install on
> the user's word, then the test script (under 5 minutes). It decides whether chams use the glow.
