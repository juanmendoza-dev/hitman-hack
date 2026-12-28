# Chams, split colour: implementation notes

Task: `docs/handoff-prompts/agent-1-chams-split.md`. For Agent 2: `git diff 86318f5..25ceb04 -- Mods/GlowProbe tools`. The SDK is unchanged.

## Summary

- **Stage reached: B.** A test build is ready. Nothing is installed, and none of this has run in the game.
- **What the exe and the shader say:** the game's "drawn twice" glow types can't show two colours. The second mark has no colour. It only cuts the covered part
  away. Made bright, such a type shows the visible part and nothing behind the wall.
- **A way that should still work:** let the game draw the glow as now, all red and through walls. Then call the same drawing once more, with only our NPCs and
  one of those types in green. Green lands on the visible part, red stays on the rest. The graphics card cuts it, in every picture, so there is no delay to tune.
- **The build has both to look at:** the four types alone, and the split.
- **It has a hook, and it writes one byte per NPC in the renderer for the length of a call. Agent 2 should review it before install.**
- **Next for the user:** after the review and the install, the test below, under 3 minutes. Then stage C, or the choice at the end of this file.

## In-game test (user, under 3 minutes)

**Before:** offline, a mission you know, no Elusive Target. In the AimAssist menu, everything unticked. Don't hold Instinct.

| | Do | Look at | Write down |
|---|---|---|---|
| 1 | Find an NPC within about 20 m who is **half behind a wall or a low wall**. Press **Num -** (or **Delete**). The top says `TEST 1 of 5` | the part you can see should be green with a blue edge | does the **covered** part glow: yes or no |
| 2 | **The main one.** Same place, press **Num -** again: `TEST 2 of 5, SPLIT`. Then step left and right, so more and less of them is covered | red on the covered part and green on the rest, on one body | **both colours at once: yes or no.** Does the edge follow the wall? Any delay? Any flicker? **Does the game stutter: yes or no.** A screenshot helps |
| 3 | Press **Num -** three more times, about 3 seconds each | `TEST 3`, `4` and `5` should look like test 1 | only what looks different |
| 4 | Press **Num -** once more | `CHAMS OFF`, everybody looks normal | anything odd |

- **If anything is odd, stop:** close the game (Alt+F4) and say at which test. That goes for a freeze, a flicker of the whole picture, or yellow text at the top.
- In tests 1 and 2 security cameras can turn green. In 3 to 5 things 47 can use do. That goes away with the next press.
- Num + (or F2) is still the old chams.
- For Agent 0 afterwards: `HITMAN 3\ZHMModLoader.log`, all lines with `[GlowProbe]`.

What it means:

| Test 1 | Test 2 | Then |
|---|---|---|
| visible part green, covered part nothing | red and green on one body | it works. Stage C |
| the same | all red | read the line `Second drawing: N shapes`. 0: we didn't find the NPCs. More than 0: they were drawn and didn't show. Agent 1 needs the log |
| the same | red, or a mix, on the visible part too | the second colour doesn't cover the first. Agent 1 needs a screenshot |
| no green, but green in test 3, 4 or 5 | - | the glow can still split, with another type. 19 to 21 have a flag that 29 lacks (see stage A). Agent 1 needs the log |
| no green in any of 1, 3, 4, 5 | - | these types don't show without Instinct after all. The glow can't split: see the choice at the end |
| covered part glows too | - | my reading of the shader is wrong. Agent 1 needs a screenshot |

## Install (Agent 0, on the user's word, after Agent 2)

Game closed. `R` = `C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail`.

1. Check that `R\mods\GlowProbe.dll` is chams step 1: SHA-256 `bb45e4c66a97687c1f82a49f73b2d3e4c804e5aec3f6f77fb7725f053c028f23`. If not, stop.
2. Copy `C:\Users\superCookie\projects\hitman-aim\glow-builds\c253da32\GlowProbe.dll` over it.
   SHA-256 `c253da3219abb8f7f494550df4a58a47ec0be086185e743128d2ba486b08386f`, built from `split-work` at `ba6e6f9`. Later commits don't change the mod's code.
3. Nothing else. `[glowprobe]` is in `mods.ini` already. All functions it needs from the SDK are in the installed `ZHMModSDK.dll` (checked).
4. After the first start, `HITMAN 3\ZHMModLoader.log` should have `[GlowProbe] ready, chams are off. Glow calls and colours: ok, second drawing: ok`.

**Rollback:** close the game, copy `glow-builds\bb45e4c6\GlowProbe.dll` back over `R\mods\GlowProbe.dll` (hash in step 1). The mod writes no files.

## Stage A: how a mark becomes a colour

SEEN: read in the 3.300.1.0 exe or in the shader's disassembly. INFERRED: follows from it. None of it has run in the game.

- **Marks.** `DrawInstinct` (`0x133FF40`, one caller: `0x11E6F1D`) gives each thing 1 mark, or 2 for types 4, 6, 7, 19, 20, 21, 25, 29. A mark is one bit in a picture of
  numbers. The full shape is drawn without a depth test (`+0x370`), the second mark with one (`+0x380`). SEEN
- **Colour.** Each thing is then coloured with one full-screen pass. It gets one fill and one outline colour of the type (settings copied by `0x13A3060`), and for
  unconscious NPCs a second pair. There is no colour for "covered". SEEN
- **The shader.** Resource `005E1295AE293AC1` in `chunk0patch4.rpkg`, `OutlineObject{Red,Green,Blue,Alpha}[Depth]_PS`. The `Depth` ones multiply colour and
  opacity by "has the second mark". So the covered part comes out as nothing. SEEN
- **Which shader for which type.** Slots 0 to 3 are the plain ones, 4 to 7 the `Depth` ones. The order in the resource agrees with the exe's `+4`. SEEN
- **Blending.** Source `ONE`, target `INV_SRC_ALPHA` (state `+0x190`, built at `0x128DBED`). With an opacity of 1, green replaces the red under it. SEEN
- **Answers to the three questions:** the second mark only decides where the type's one colour is drawn. It has no colour of its own. No single write gives it one.
- **Calling it twice.** It takes its picture of marks from a pool and gives it back, clears its stencil bits, puts the camera matrix back, and only reads the nodes. It sets two
  fields of the view (`+0x120`, `+0x644`) to 0 before it draws, the same in each call. SEEN. So a second call after the first should be safe. INFERRED
- **The depth buffer on the graphics card.** Each texture keeps note of its own state, and a switch to the state it has does nothing (`0x12478C0`). The drawing switches the depth
  buffer to what it needs at its start (`0x1340CF2`) and leaves it there, so the second call finds it right. The same goes for the picture it draws on (`0x1341A4E`). SEEN
- **Threads.** The type byte (node `+0x61`) is written by `0x123D350`. For NPC models that comes from `0x123D830`, called by the renderer's message loop `0x1199A30`. SEEN. The same
  loop calls `0x1194F80`, which calls slot 1 of a node with the arguments that the camera node's slot 1 (`0x11DF110`) takes, and that one starts the drawing directly. SEEN. That the
  node there is the camera is INFERRED from the arguments. If so, the two never overlap. Nodes are also destroyed from other places, not followed further
- **24 against 29.** Every table I found treats them the same, except the priority (1 and 5) and the number of marks. SEEN
- **19, 20 and 21 are not like 29.** For them the game also sets bit 31 in the node's flags (`0x123D350`, table `0x123D5CC`), for 24 and 29 it doesn't. SEEN. So changing only the
  type byte, as the split does, fits 24 and 29. It wouldn't fit 19 to 21. What reads that bit wasn't found
- **Tolerance.** For the second mark the body is pulled towards the camera by 1% of the distance, at most 20 cm. Somebody pressed against the far side of a thin wall can show
  some green. SEEN

I read the packages with a small read-only script, in the game folder, and copied single resources out. Nothing there was changed. `dxc.exe` from the Windows SDK did the
disassembly. No tool was installed.

## What the build does

- **Num + or F2:** chams of step 1, unchanged.
- **Num - or Delete:** test 1 to 5, then off. Every living NPC within 100 m gets the test's type, without rays.
- **Tests 1, 3, 4, 5:** types 29, 19, 20, 21. No hook. At most 31 NPCs, two marks each.
- **Test 2, the split** (`SplitDraw.cpp`): NPCs are type 24, red. At most 40, as now. A hook on `0x133FF40`, only in place during this test:
  1. calls the game's drawing with the game's own arguments,
  2. collects the things in the view's two lists whose type is 24,
  3. sets those to 29, and calls the drawing again with a copy of the lists that has only them,
  4. sets them back to 24, but only where it still finds 29.
- If a list can't be read or makes no sense, step 3 is left out for that picture and the NPCs stay red. The sign says so.
- Type 29 was picked for the split because only security cameras use it, by its name. 19 to 21 are things 47 can use.

**The limit of marks:** 63 per drawing is fixed by the picture's format (4 numbers of 16 bits, one bit for 47). It can't be raised. But each extra drawing has its own 63, so the
build does up to 4 of 31 shapes. The limit that stays is the first, red drawing: 63 shapes together with the game's own glows. Stage C can split that one in the same way. The log
now says how many shapes our NPCs have, which was not known: one NPC can have more than one.

**What else changes colour:** type 29, security cameras. Types 19, 20, 21, things 47 can use, has selected, or has let go. Type 24 is for the opponent in Versus mode. By the names in the exe, not seen in the game.

## Tests

- **`build-aim.bat`:** BUILD OK.
- **Lab:** `tools\lab\run.bat`, 55 of 55 passed, at `25ceb04`.
- **`glow`** (163 checks, 108 before): the finished DLL and the game's own exe code in a made-up level. The drawing itself is a stand-in behind the game's real first instruction. It
  notes what each call is given.
- **Planted mistakes:** 22 in the new code, all noticed. Two weren't at first, so the test got stricter. The last commit changes only the test.
- **A green lab doesn't show what the game draws.** It shows that the calls get the right things and that everything is put back.

## Untested

- Everything on the screen: that types 19, 20, 21, 29 show without Instinct, that the second call draws, that green covers red.
- The cost. The split adds three full-screen passes on the graphics card for each shape: two for its marks and one for its colour. If the game stutters in test 2, that is a result.
- Glass, bushes, NPCs at 45 m or more, and the frame rate: they are in stage C's test.
- Death, restart and loading while the split is on: in the made-up level only.
- Mirrors, scopes and camera screens. Each view that draws glows gets its own second drawing.
- One oddity of the game: while collecting, it asks a table with the place in the list instead of the thing's number. In our shorter list the places differ, so it could leave out
  another NPC than in the first drawing. INFERRED

The slow change of colour and the red NPC at the fountain in step 1 weren't looked into. Both come from the rays, which the split doesn't use.

## Self-check

| | |
|---|---|
| Null checks | the lists, the node table and each node go through guarded reads. A missing node is passed over |
| Loop bounds | a list over 4,096 is refused. 124 shapes, 31 for each drawing, so 4 extra drawings at most |
| Pointers over frames | none. Nodes are looked up in each picture and used until the hook returns |
| Allocations per frame | none, counted in the test for the hook, the update and the sign. The log may allocate, every 2 seconds and on events |
| Threads | the hook runs on the drawing thread. A second drawing at the same time, or within ours, is only passed on. The game thread reads three numbers from it |
| Writes to the game | 1. type overrides on NPCs, by the game's calls, as in step 1. 2. colours of the types in use, by the game's setters, as in step 1. 3. **new:** node `+0x61`, 24 to 29 and back, within one call. 4. **new:** 5 bytes of code at `0x133FF40` while test 2 is on |
| Before the hook | the build, the first 29 bytes of the function and its one caller have to be the known ones. A foreign hook there is refused, and one put over ours is left alone |
| Hook taken out | next test, off, level cleared (at the next update in play), mod unloaded. The DLL stays loaded, so a thread inside it is safe |
| Files | `Mods/GlowProbe/Src/{SplitDraw,GlowProbe,Chams,GlowLooks}.*`, `tools/glow/scene.cpp`, `tools/lab/suites.py`, this file |

**For Agent 2, look here first:** the thread route above, whether anything reads node `+0x61` while the hook has it at 29, the second call's arguments in `OnDraw`, and switching the
hook on and off while the game runs (MinHook stops all threads for a moment).

## If the glow can't split

Not needed unless the test says so. No fallback is built. The two other ways, from my reading:

| | Own body shapes over the skeleton (route D) | Drawing the real model again (route E) |
|---|---|---|
| Looks like | a mannequin: rounded limbs over the NPC, not their real outline | the real body |
| Split | true, at the wall's edge | true, at the wall's edge |
| Work | medium. The skeleton is read already. The three depth problems in `docs/research/chams.md` come first | much more. The game's skinning code is known from the spin work, but not how to draw a model with it |
| Risk | low to medium: it only reads the game and draws on top | high: new hooks deep in the renderer, crashes likely on the way |

## Entry for PROJECT.md

> 85. 2026-12-28: chams split, stages A and B (`Mods/GlowProbe`, notes `docs/reviews/chams-split-impl.md`). Read in the exe and the shader: the two-mark glow types can't carry two colours, the second mark
> only cuts the covered part away. New way, not seen in the game yet: a hook on `DrawInstinct` draws our NPCs a second time as type 29 in green over the red type 24. Test build `c253da32`: Num - or Delete steps through types 29,
> split, 19, 20, 21, off. BUILD OK, lab 55 of 55, 163 checks on the exe's own code. Not installed. Next: Agent 2 reviews (hook and a render-data write), then install on the user's word, then the test of under 3 minutes.
