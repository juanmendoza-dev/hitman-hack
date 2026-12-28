# Chams, step 1: implementation notes

Task: `docs/handoff-prompts/agent-1-chams.md`. Spec: `docs/specs/chams.md`. For Agent 2: `git diff 9466553..eed85cb -- Mods/GlowProbe tools`. The SDK is
unchanged, so `sdk/aimassist.patch` is too.

## Summary

- **One key, Num + or F2, makes every living NPC within 100 m glow.** Green: the camera has a free line to them. Red: it doesn't. The same key puts everything
  back. Off at every start.
- **Every NPC wears a text, also behind walls.** It says what we did. So a missing glow can be told from a missing mark.
- **Whether the glow goes through walls is still open.** I found nothing in the exe that stops it at a wall, and no difference to the way Instinct shows people.
  But the last step, the shader, isn't in the exe. Only the game can answer it, and the test below does in one look.
- **Tested:** the DLL to install, on the game's own code in a made-up level: 108 checks. 12 planted mistakes, all noticed. The seen/blocked rule agrees with
  43 of the 46 marks from the recordings that can be compared. The other 3 are the known ones at 45 to 49 m.
- **A green lab doesn't show that the game draws the glow.** It only shows that the right calls are made and undone.
- **Not tested:** the real game. Nothing is installed.
- **Next:** Agent 0 installs it on the user's word, then the test, under 5 minutes. After that Agent 2.

## In-game test (user, under 5 minutes)

**Before:** offline, one mission you know, no Elusive Target. In the AimAssist menu, everything unticked. Don't hold Instinct unless a step says so.

| | Do | Look at | Write down |
|---|---|---|---|
| 1 | Stand where you see several NPCs. Press **Num +** (or **F2**) | the text over them says `23 seen, marked`. Do they glow green? | green: all, some or none. If some: the text over one that doesn't glow. **No green is a result too, go on to step 2** |
| 2 | **The main one.** Go behind a wall, so an NPC within 30 m is fully covered. Aim at them. The text over them says `24 blocked, marked` | a red glow through the wall? Wait three seconds. Then hold Instinct for three seconds | without Instinct: yes or no. With: yes or no. And the line at the top that starts with `At the crosshair`. **Only if there was no red at all:** stay there, press **Num +** (off), hold Instinct. Does this NPC show through this wall now? Then **Num +** again |
| 3 | Walk out from the wall and back, twice. Watch the NPC as you step out | they stay red for up to half a second in plain view, then turn green. Does it flicker? | **red in the open: yes or no.** Flicker: yes or no |
| 4 | Press **Num +** (off). Then on again, and restart the mission. After it, press **Num +** once more, look at the texts, and switch off | first: everybody looks normal. After the restart: no crash, chams are off. Then the texts are like in step 1 | anything odd. Many texts with `refused: the game has type 23` or `24`: yes or no |

- **Only judge step 2 on an NPC whose text says `blocked, marked`.** Any other text means the fault is on our side, not the wall. Take another NPC.
- **If anything is odd, stop:** close the game (Alt+F4) and tell Agent 0 at which step. That goes for a freeze, a flicker of the whole picture, or text in yellow at the top.
- **Red in the open** (step 3) is the comparison for step 2. An NPC you can see at about 45 m whose text says `blocked` does as well.
- While chams are on, NPCs lose their own Instinct colour. A target is green or red like everybody else.
- For Agent 0 afterwards: `HITMAN 3\ZHMModLoader.log`, all lines with `[GlowProbe]`.

What step 2 means:

| Text over the NPC | Red glow | Then |
|---|---|---|
| `blocked, marked` | without Instinct | it works. The next step is the menu |
| `blocked, marked` | only with Instinct held | the game leaves out a step without Instinct. A new research task |
| `blocked, marked`, and the top line says `fade 255` | never behind a wall, **but red in the open** (step 3) | the drawing cuts it off at the wall. The glow route ends, route D needs the user's word. If the game's own glow did show through that wall with chams off, Agent 1 looks at the log first: then something does differ |
| the same | never, not in the open either | no answer about walls: this red never draws. Agent 1 needs the log |
| `blocked, marked, not drawn` | never | the game left this NPC out before drawing. Not the wall's fault as far as I know. Agent 1 needs the log |
| `... hidden by the game` | never | the game has switched this body off altogether. Take another NPC |
| `refused`, `no mark left`, `not tested yet`, `out of range` | - | we didn't mark them. Take another NPC |

## Install (Agent 0, on the user's word)

Game closed. `R` = `C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail`.

1. Check that `R\mods\GlowProbe.dll` is the first probe: SHA-256 `b55a3ed2c80534d8bb6d052186c8ee9290b6c4cd2accdb48533a7a617a5ae240`. If not, stop.
2. Copy `C:\Users\superCookie\projects\hitman-aim\glow-builds\bb45e4c6\GlowProbe.dll` over it.
   SHA-256 `bb45e4c66a97687c1f82a49f73b2d3e4c804e5aec3f6f77fb7725f053c028f23`, built from `chams-work` at `6cc07dd`. The mod's code on `main` is the same.
3. Nothing else. `[glowprobe]` is in `mods.ini` already. The 12 functions it needs from the SDK are in the installed `ZHMModSDK.dll` (checked).
4. After the first start, `HITMAN 3\ZHMModLoader.log` should have `[GlowProbe] ready, chams are off. Glow calls and colours: ok`. With another reason the
   mod stays off and says so on the screen when the key is pressed.

**Rollback:** close the game, copy `glow-builds\b55a3ed2\GlowProbe.dll` back over `R\mods\GlowProbe.dll` (hash in step 1). To be rid of both: put
`mods.ini.bak-glowprobe` back and delete the DLL. The mod writes no files.

## Through walls: what the exe says

SEEN: read in the 3.300.1.0 exe. GUESS: likely, not proven. None of it has run in the game.

- **No wall check on the way to the renderer.** An NPC is left out of the glow list only for its distance, being outside the picture, or three flags in its render node
  (`0x12AE750` to `0x12AE9F4`). The three flags are the model's ordinary "visible" switches (`0x11C9570`), the same for each glow type. SEEN
- **A glowing NPC is put into the picture's list of visible objects by the glow step itself** (`0x12AEB11`). SEEN
- **The mask is drawn with the depth test off, and so is the final picture** (`0x1290189`, `0x1291424`). Only the second mark of the two-mark types has it on
  (`0x12902B5`). 23 and 24 have one mark. SEEN
- **Same path as Instinct's people.** Types 1, 2, 3 and 8 use the same shader and the same states as 22, 23 and 24 (`0x1341C54`). SEEN
- **The two switches** (`0x11E1A46`): one is a property of the view, the other comes from a renderer setting (`0x120CE76`). I found no tie to Instinct. If the second is on
  and the first is off, 22 to 24 are dropped, but so are the normal NPC types 1 to 3 (`0x12AEAAF`). SEEN. So this can't be the difference to Instinct.
- **Types 19 to 24 don't need Instinct at all** (table `0x12AEF94`). SEEN
- **Open:** the shader gets the depth buffer. It is probably only for a softer edge at some types. GUESS. The shader is in the game's files, not in the exe.
- **Why the first run may have shown nothing behind walls:** purple existed only after the bright key at the very end, and only on NPCs that had type 24 then. The NPC that Instinct showed
  without purple may simply not have been marked. GUESS. That is what the texts are for now.

So there was no reason to stop, and no proof that it works.

## Defaults I chose

- **24 is blocked, 23 is seen**, the other way round than the task's default. 24's fill has been seen in the game, 23's never. The wall test is about the blocked
  type, so a missing glow there can't be blamed on a type that never fills. Also, 23 may draw over 47 (`0x1341B09`), and with 24 behind walls that is less often in the way.
- **At most 40 NPCs at a time**, nearest first. The renderer has 63 marks a picture (`0x1340B40`), and the game's own Instinct glows need some. 23 and 24 take one each
  (`0x1342654`). The others say `no mark left`.
- **Range 100 m from the camera.** A marked NPC keeps its mark up to 105 m, and isn't swapped for one that is less than 5 m nearer. So nobody flickers at the edge.
- **Colours:** full up to 150 m, gone at 200 m. Width and vignette from type 8, the target's glow. Fade speed 255: a change of type starts the glow from zero again, and
  a slower one would blink each time.
- **Seen or blocked:** 4 NPCs a frame, longest wait first, up to 7 joints each, so with 40 NPCs each has a turn every 10 frames. At most 28 rays, about 0.07 ms at the
  2.0 to 2.7 µs a ray in the recordings. A change has to be seen twice, 0.2 s apart. In 1,500 recorded frames that takes 110 colour changes down to 47, 94 to 27 and 70 to 37.
- **An NPC gets no mark before its first ray.** So nobody starts in the wrong colour.
- **A level change, restart or load switches chams off.** Press the key again.
- **The other three keys and type 19 are gone.**

## What happens to the glow

| When | What the mod does | What is left in the game |
|---|---|---|
| Key, off | takes ours off each NPC in the same update, then puts both types' colours back | nothing |
| NPC dies, or goes out of range | takes ours off | nothing |
| NPC gets another model | never touches the old one again, marks the new one | nothing on the new one |
| The game takes the NPC out of its list | touches nothing. Puts them back when they return, also when chams are off by then. The sign says how many | the glow until then, if the model is still there |
| The game has its own override on an NPC | leaves them alone, the text says which type | the game's |
| The game takes ours off | tries again after a second | nothing |
| The game changes a colour of 23 or 24 meanwhile | says so. When switched off, the game's change stays and the rest is put back | the game's change |
| Restart, other level, load | forgets the NPCs. Colours: if the settings object stayed and still has ours, puts them back once the level is ready. Otherwise leaves the new level's alone | nothing on NPCs, if the game makes them anew (GUESS). If it keeps their models, our type stays on them and reads as the game's own. Step 4 shows it. Another level load then clears it (GUESS) |
| The mod is unloaded | **calls nothing**, warns in the log. It runs on another thread, where the game's calls aren't safe | glow and colours, until the level is loaded again |

## Every write to the game

| Write | How | When |
|---|---|---|
| Glow override on an NPC's model | game function `0x11C7A60` (slot 75) | only when the NPC's type changes |
| Taking it off | game function `0x11C7AA0` (slot 76) | the same |
| Six settings of types 23 and 24 | the game's setters, as in the probe | on and off |

- No direct write to game memory. No files. The ray is the recorder's, on layer 13, unchanged.
- **New reads:** the model's render node (`+0xB8`), for the text `not drawn`: type `+0x61`, fade `+0x95`, flags `+0x10`. Guarded, and only if the node points back to
  that model. SEEN `0x1239CD4`, `0x123D53A`, `0x12AEA5A`

**Checked right before each call:** as in the probe: game build, vtable, both slots, that reference and pointer agree, whose override it is. Read back after each call.
Both colours must be set or chams stay off: a type without ours could be invisible and look like a wall that hides it.

## Tests without the game

- `tools\lab\run.bat`: all 55 passed, none skipped. New in it: `glow` and `sight-1` to `sight-3`. `build-aim.bat`: BUILD OK.
- **`glow`** (108 checks): everybody marked, newcomers, seen and blocked, flicker at an edge, bones that can't be read, the limit of 40, the range, death, NPCs put away, other models, foreign
  overrides, both colours and their way back, broken settings, restart, wrong build, wrong slots, wrong ray function, no camera, unloading, no allocation in an update.
- **`sight-1` to `sight-3`** (49 checks): the F6 and F7 marks from the three recordings through the mod's own rule (`SightRule.h`), with the game's own rays of the two seconds before.
  All 20 hidden ones blocked, all 7 partly covered ones seen, 16 of 19 visible ones seen, all except frames 2256, 2226 and 2374. Those are 45 to 49 m away with a single ray, and the test expects them as
  known misses.
- **Planted mistakes:** 12, all noticed. Three weren't at first, so the test got stricter.
- `python -I tools\glow\glow_test.py --dll <file>` tests a finished build. The DLL to install passes.

## Untested

- That a restart makes the NPCs' models anew. If not, our types stay on them, see the table above.
- Fade speed 255 in the game. The first run used type 8's speed.
- Whether the glow shows through walls, and what a type 23 fill looks like.
- Glass and bushes: the ray goes through glass, so somebody behind it counts as seen. Bushes probably block it.
- Some NPCs at about 45 m may be red although you see them. Known from the recordings, cause unknown.
- The camera is what "sees", not 47's eyes. At a corner the two differ.
- Everything else in the level that uses type 23 or 24 turns green or red too, while chams are on.
- What `fade` really does on the screen. I read it in the exe only.
- Weapons and held items: left out, as in the probe.
- The log has a line every 2 seconds while chams are on. Its cost in the game isn't measured.

## Self-check

| | |
|---|---|
| Null checks | game, scene, actor manager, camera, registry, actor, spatial entity, collision manager: before each use. Model, render node and settings through a guarded read. No model: refused |
| Loop bounds | NPC list: a count over 500 is refused. Records: 1,000, a new one is left out when full. Labels: 128. Joints: 7. Marks: 40 |
| Pointers over frames | none is used. NPC, reference and model address are numbers that are compared with the game's list first. The NPC list is emptied after each update. The ray's hit is released after a frame's last ray |
| Allocations per frame | none, counted in the test. The log may allocate, every 2 seconds and on events |
| Passes over the actor list | one per update |
| Threads | the game is only called in the play-mode update. The drawing thread gets a copy, under a lock held for the copy. `ClearScene` only leaves a note |
| Off | reads two keys and the loading stage, nothing else |
| Files | `Mods/GlowProbe/*`, `tools/glow/*`, `tools/lab/{build,coverage,lab,suites}.py`, this file. `AimAssist`, `Recorder` and the SDK unchanged |

**For Agent 2, known and left:** if the game's "take it off" ran and the override is still on afterwards, `Chams::TakeOff` logs `ours didn't come off`, but drops the NPC and doesn't try again.
The sign then says nothing of ours is left. The real function clears the flag in every test, so I don't expect it.

## Entry for PROJECT.md

> 81. 2026-12-28: chams step 1 built (`Mods/GlowProbe`, notes `docs/reviews/chams-impl.md`). Num + or F2 marks every living NPC within 100 m, nearest 40: type 23 green for seen, 24 red for
> blocked, with a text over each one. Through walls is still open: nothing in the exe stops the glow at a wall, but the shader isn't in the exe. BUILD OK, lab 55 of 55, 108
> checks on the exe's own code, recorded marks agree except the 3 known ones at 45 to 49 m. Never run in the game, not installed. Next: install `bb45e4c6` on the user's word, then the
> 4-step test. Agent 2 reviews after it.
