# Chams, static at the edge and the split as the real chams: implementation notes

For Agent 2: `git diff 238d112..e199ad6 -- Mods/GlowProbe tools`. The SDK is unchanged.

## Summary

- **The static: very likely cause found, not fixed.** I read it in the game's code, and the 2-minute test below can confirm it. With upscaling on (DLSS, FSR or similar), the game shakes its depth picture a little in every frame, on purpose, to get smooth
  edges. The glow is not shaken along, and it is drawn after the smoothing. So at the edge of a planter the answer "in front or behind?" changes from frame to frame for a thin
  line of pixels, and those flip between green and red.
- **I can't remove it cleanly.** Every way I found brings something worse: a red rim around everybody, green through thin walls, or a delay. So nothing about it was changed, and
  **you will still see it in this build.**
- **What should make it nearly go away: the game's upscaling turned off.** If you like the result, it is a setting to keep, not a mod change.
- **The split is now the chams.** F2 or Num + switches it on and off. It is off at every start. The old one-colour chams, the five tests, their keys and the texts over NPCs are gone.
- **62 NPCs at once, the nearest**, instead of 40. In truth it is a bigger step: before, an NPC's hair and clothes used up marks of their own, so by my reading only about 8 NPCs near you
  got everything.
- **Agent 2's L1 to L5 are fixed.** M1, the cost, is capped but not measured: the crowd step of the test decides.
- **Nothing is installed, and this has never run in the game.**
- **Agent 2 should review it before install.** This build changes what goes into the game's own glow drawing, not only what comes after it, and my test can't show a picture.

## In-game test (user, under 5 minutes)

**Before:** offline, a mission you know with a crowd, no Elusive Target. In the AimAssist menu, everything unticked. Hold Instinct only in step 5.

| | Do | Look at | Write down |
|---|---|---|---|
| 1 | Press **F2**. The top says `Chams on` for a few seconds | everybody glows: green where you can see them, red where you can't. No texts over them | anybody near you without a glow? |
| 2 | An NPC behind a planter. Stand still for 5 seconds, then step left and right | the line where green meets red | static: the same as last time, less, or more. Any delay: yes or no |
| 3 | An NPC behind a fence, and one behind glass | the bars and the glass | what colour they are behind each |
| 4 | Walk into the biggest crowd you know and turn around quickly. Press **F2** off and on again there | how smooth it is with and without | **does it stutter with chams on: yes or no.** Is anybody far away without a glow (fine beyond 62) |
| 5 | Hold **Instinct** for 3 seconds near some NPCs. If a hiding place is close, do it once from inside it | NPCs stay red and green | wrong colours, flicker, or an NPC that is only red in plain sight |
| 6 | Restart the mission from the menu | everybody looks normal. After F2 they glow again | anything odd |

- **If anything is odd, stop:** close the game (Alt+F4) and say at which step. That goes for a freeze, a flicker of the whole picture, or yellow text at the top.
- Security cameras can turn green while chams are on. That is known.
- For Agent 0 afterwards: `HITMAN 3\ZHMModLoader.log`, all lines with `[GlowProbe]`.

### The static and the upscaling, under 2 minutes

**This one works today,** with the build that is installed now: press **Num -** twice for `TEST 2 of 5, SPLIT` in place of F2.

1. Chams on, stand still at the planter where you see the static.
2. Open the game's graphics options. Find the option for upscaling, the one that names DLSS, FSR or XeSS. **Write down what it is set to**, then turn it off. If there is a
   resolution scale next to it, put that at 100%.
3. Back to the same planter.
4. Put the options back if the game now runs too slowly.

| You see | Then |
|---|---|
| the static is gone or much weaker | the cause is confirmed. Your choice: upscaling off, or a little static. A milder upscaling setting (quality instead of performance) lies in between |
| no difference | my reading is wrong. Then I need a log from the new build: it says how big the depth picture is and how far it moves |

A little can stay with upscaling off: the glow has hard edges by nature, and the shaking doesn't stop entirely.

## Install (Agent 0, on the user's word, after Agent 2)

Game closed. `R` = `C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail`.

1. Check that `R\mods\GlowProbe.dll` is the split test: SHA-256 `c253da3219abb8f7f494550df4a58a47ec0be086185e743128d2ba486b08386f`. If not, stop.
2. Copy `C:\Users\superCookie\projects\hitman-aim\glow-builds\b99cd929\GlowProbe.dll` over it.
   SHA-256 `b99cd9295dc8a9adf83c1f94ac65fbacd403ad5f8c9d158d00ce6f1d3d00be18`, built from the main folder at `e1e9262`.
3. Nothing else. `[glowprobe]` is in `mods.ini` already. All 11 functions it needs from the SDK are in the installed `ZHMModSDK.dll` (checked).
4. After the first start, `HITMAN 3\ZHMModLoader.log` should have `[GlowProbe] ready, chams are off. Glow calls: ok, colours: ok, drawing: ok`.

**Rollback:** close the game, copy `glow-builds\c253da32\GlowProbe.dll` back over `R\mods\GlowProbe.dll` (hash in step 1). The mod writes no files.

## Part A: the static

SEEN: read in the 3.300.1.0 exe. INFERRED: follows from it. None of it has been watched in the game.

- **The shaking.** `0x11DD680` moves the camera's projection in every frame by a repeating pattern: 8 steps, or 32 or 72 with an upscaler. With an upscaler the shift is doubled
  and divided by the render scale (`0x11E0588`). SEEN
- **The glow doesn't shake.** `DrawInstinct` sets exactly those two numbers of its view (`+0x360`, `+0x364`) to 0. The depth picture it is compared with was drawn with them. SEEN
- **The depth picture is small and gets stretched.** With an upscaler the game stretches it to the full size before the glow is drawn (`ZRenderSuperSample::Apply`, event
  `SuperSampleApplyDepth`, called at `0x11E5DE3`). I saw nothing in that pass that takes the shift back out. SEEN, but how it samples wasn't read
- **Nothing smooths it afterwards.** The glow comes after the upscaling, and green or red is a yes or no for each pixel. SEEN
- **Size.** At half the render size: about 1 pixel each way, plus blocks of 2 pixels. Without an upscaler: about a quarter of a pixel. INFERRED
- **This computer's settings** in the registry: 2560 x 1080, `SSAAMethod` 2, `SSAAQuality` 0, `SuperSampling` 500. That looks like an upscaler at a low render size. INFERRED
- **That this is the static you see,** and that the red specks on a green chest are the same thing at the body's own steps (an arm in front of the chest): INFERRED. The log line and
  the settings test can confirm it.

| Way to fix it | Why not |
|---|---|
| shake the glow along with the depth picture | the glow's own edge then shakes against the smooth picture, and red shows as a flickering rim around everybody |
| pull the green further towards the camera | the specks go, but green shows through thin walls and railings, which is the wrong answer in the place where it matters |
| decide over several frames | a delay. The instant change is what the user likes |
| turn the game's shaking off | the whole picture gets jagged edges |
| write our own mask shader | the shader belongs to the game's files. It would be a new drawing path, a much bigger job than this task |

## Part B: what the build does

- **On:** every living NPC within 100 m gets type 24 by the game's own call, new ones in the next update. The only limit is the game's own list of 500.
- **Each picture,** in the hook on `DrawInstinct` (`0x133FF40`):
  1. find our NPCs in the view's lists, and which parts belong to which NPC, with the game's own table. Sort them by distance to that view's camera,
  2. set them to type 23, which is hidden while chams are on, and call the game's drawing with its own untouched arguments. Our NPCs take no marks in it,
  3. the nearest 62: one drawing in red (type 24, through walls), then two in green (type 29, only where nothing is in front),
  4. put every type back to 24. This also happens when a drawing throws.
- **If a list can't be read,** only the game's own drawing runs. Everybody is plain red then, and a yellow line at the top says why.

**Why 62.** A drawing has 63 marks, fixed by the picture's format. Red takes one for an NPC, green two. So 62 NPCs fill one red and two green drawings exactly. The game draws
at most 1,024 shapes in one drawing, and 62 NPCs with 11 parts each stay under that. More NPCs would mean more drawings, and the cost of these three isn't known yet. The 62 count
only NPCs in the view, not those behind you. Beyond that an NPC gets neither colour, so red always means covered.

**Why it was fewer before.** SEEN: the game gives every item in its list a mark, also parts that are then drawn with their NPC. An NPC has 7 to 11 shapes, so 63 marks were gone after
about 8 NPCs. The log of the last run agrees: about half of its lines say `124 shapes in 4 drawings, too many shapes`. As type 23 with a reach of 0 a part takes no mark, and it is still drawn with its NPC, because only the NPC's own type counts there (`0x1340B6A`, `0x1340E7B`, `0x1341ACF`).

**Cost (M1).**

| | Each shape | Each NPC |
|---|---|---|
| Red | 1 mark, 1 cut-out | 1 pass over the picture, limited to the cut-out |
| Green | 2 marks, 1 cut-out | the same again |

- That can't get smaller with the game's drawing. What was saved: no marks and no colour passes for parts, and our NPCs are no longer in the game's own call.
- **Passes go down,** by my reading: at most 124 now, one per NPC and colour. Before it was up to 187, most of them for single parts, and those are smaller ones.
- **Small draws go up,** because 62 NPCs really are drawn: about 2,500 with 8 shapes each.
- Which of the two counts more on the graphics card isn't known. Only the game can tell.
- On the processor: 0.1 ms for a picture with 94 NPCs and 736 shapes, in the made-up level. The log has the real number, `at most N ms`.
- If the crowd stutters: `c_MostDrawn` in `SplitDraw.h`. 31 is half the cost.

**Agent 2's findings:**

| | Now |
|---|---|
| L1 | types and the busy flag are put back in a `__finally`. Tested with a drawing that throws in each of the three calls |
| L2 | the type is written with a guard, and only over the value it should have |
| L3 | our type counts as ours until it is seen to be off, and is tried again in every update. Tested with a game call that does nothing |
| L4 | a cleared level sets a pause flag at once, so the hook only passes the game's call on in loading screens. It comes out with the next update in play, as before |
| L5 | an NPC and its parts are always in the same drawing. When they don't fit in 1,024 shapes, red takes a second one |
| M1 | see above |

**One oddity of the game, from the last notes:** when it hands out marks, it looks up an item's place in the list in the table of parts, instead of the item's number (`0x13405CA`). By chance that
could leave out an NPC. Our lists put a part in such a place, which needs no mark. SEEN and tested.

**Instinct.** The view has a third list, for Instinct. SEEN: the game puts only types 6, 25 and 30 in it (`0x12B0782`), so none of our NPCs are ever in there. A thing with the hidden type 23 is left
out by its distance (`0x1340825`) before the fade is worked out, so the reach of 0 is never divided by. The code that fills the lists treats 23, 24 and 29 alike, so it wouldn't
matter if it read a type while the drawing has it changed.

**What else changes on the screen while chams are on:**

- Things with the game's type 23 don't glow in Instinct. By the notes that is 47 seen in a hiding place, a guess from the name.
- Things with type 29 are green: security cameras, by the name.
- The game's other glows have more marks left than without chams, so in a crowd you may see more of them in Instinct.

**The log,** every 2 seconds while on: NPCs in range, marked and refused; NPCs in view, split, shapes, drawings, time; the size of the picture and of the depth picture, the upscaler, and how far the
depth picture was shifted; the NPC at the crosshair.

## Tests

- **`build-aim.bat`:** BUILD OK, in the worktree and in the main folder.
- **Lab:** `tools\lab\run.bat`, 52 of 52 passed at `e199ad6`, the same files as the merge `e1e9262`. Three suites fewer than before: they tested the ray rule, which is gone.
- **`glow`**, 155 checks: the finished DLL on the game's own exe code in a made-up level. The drawing itself is a stand-in that hands out marks like the game, with the game's own tables, and
  finds parts with the game's own functions. After the last build it was run once more on the very file in `glow-builds`.
- **Planted mistakes:** 39 in the new code, all noticed. Two weren't at first, so the test got stricter.
- **A green lab doesn't show what the game draws.** It shows that the calls get the right things and that everything is put back.

## Untested

- Everything on the screen: that parts come out in both colours with their NPC, and that type 23 really hides them in the game's own call.
- The cost on the graphics card, and any stutter.
- Holding Instinct. By my reading nothing changes for our NPCs, see below. The stand-in drawing doesn't have the game's Instinct list in it.
- The cause of the static, until the settings test.
- Glass, fences, mirrors, scopes and camera screens. Each view that draws glows gets its own three drawings.
- Death, restart and loading: in the made-up level only.
- For one or two frames after F2 the renderer still has the old colours. Something may flash. The same was so in the last build.

## Self-check

| | |
|---|---|
| Null checks | the lists, the node table, the table of parts, the camera and each node go through guarded reads. A node that is missing is passed over |
| Loop bounds | lists over 4,096 are refused, 4,096 shapes and 512 NPCs in a picture, 256 steps through a chain in the table of parts, 1,024 items in a drawing. Each of our drawings holds at least one NPC, so the loop ends |
| Pointers over frames | none in the drawing. An NPC's model is kept as a number and compared with the game's list before use, as before |
| Allocations per frame | none, counted in the test for the hook, also with a crowd, the update and the sign. The log may allocate, every 2 seconds and on events |
| Threads | the hook runs on the drawing thread. A drawing within ours, or at the same time, is only passed on. The game thread reads numbers from it and sets two flags |
| Writes to the game | 1. type overrides on NPCs, by the game's calls. 2. colours and reach of types 23, 24 and 29, by the game's setters. 3. node `+0x61` of our NPCs and their parts, 24 to 23 or 29 and back, within one call. 4. 5 bytes of code at `0x133FF40` while chams are on |
| Before the hook | the build, the first 29 bytes of the function and its one caller have to be the known ones. A foreign hook there is refused, and one put over ours is left alone |
| Put back | off, death, out of range: at once. Level cleared: the drawing at once, the hook at the next update in play. Unload: the hook comes out, types and colours stay until the level is loaded again, as before |
| Files | `Mods/GlowProbe/CMakeLists.txt`, `Mods/GlowProbe/Src/{GlowBodies,SplitDraw,Chams,GlowLooks,GameMemory,GlowProbe}.*`, `tools/glow/{scene.cpp,glow_test.py}`, `tools/lab/{build,suites,coverage}.py`, this file |
| Deleted | `SightRays.{h,cpp}`, `SightRule.h`, `tools/glow/sight_test.{cpp,py}`. AimAssist's `BoneRead.cpp` and the recorder's `RayCaster.cpp` are only no longer built into this mod |

**For Agent 2, look here first:** `DrawSplit` (the types are changed before the game's own call now), `GlowBodies::AddShape` and `GlowLinks::FindParent` against `0x13409FC` and `0x58E770`, the hidden type 23
(`GlowLooks::Hide`), and whether anything else reads node `+0x61` in between.

## PROJECT.md entry

94. 2026-12-28: the split is now the normal chams (`Mods/GlowProbe`, notes `docs/reviews/chams-polish-impl.md`). F2 or Num +, off at every start, nearest 62 NPCs in view, no texts over NPCs. Ray chams and the five tests removed. Agent 2's L1 to L5 fixed. The static at the edges very likely comes from the game's upscaling: its depth picture shakes, the glow doesn't. No clean fix, a settings test of 2 minutes can confirm it. BUILD OK, lab 52 of 52. Build `b99cd929`, not installed, never run in the game. Agent 1 advises an Agent 2 review before install.
