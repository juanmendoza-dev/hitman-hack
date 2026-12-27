# Chams research

2026-12-26, game build 3.300.1.0. Research only: nothing here has been run in the game or the lab.

## Summary

- **Possible? Very likely yes**, with one colour per NPC: green when seen, red when blocked, both changeable.
- **Best route:** the game's own Instinct glow. The game can already draw an NPC's shape through walls, and a few glow types are drawn
  even with Instinct off.
- **How sure:** about 85% that a one-colour glow through walls works (my estimate). Every step I could read
  says yes. The last one, the shader that makes the final picture, isn't in the exe.
- **Not known yet:** how it looks (fill, outline, strength), and how a mod gets at the game's colour settings.
- **Half green, half red on one body:** possible in principle, but not known to work with the glow. The sure ways are much more work.
- **Red or green has to come from us.** The plan is a ray from the camera to the NPC. That ray has never run in the game either.
  The recorder clip that is already planned tests it.

**SEEN** = read in the exe (addresses are RVAs), the SDK or this repo. **GUESS** = likely, not proven.

## A choice to make: one colour or split

| | One colour per NPC | Split per pixel |
|---|---|---|
| Looks like | The whole NPC is green or red | The part behind the wall is red, the rest green |
| NPC behind a low wall | Needs a rule, for example "head or chest visible = green" | Head green, legs red |
| Route | Game's glow | Own drawing of the NPC, or body shapes |
| Work and risk | Small | Large |

Nothing is decided here. The second experiment below also shows whether the glow can do any kind of split.

## Routes compared

| | A. Game's glow | B. Materials | C. Intercept D3D12 draws | D. Own body shapes | E. Redraw the NPC model ourselves |
|---|---|---|---|---|---|
| Through walls | The shape: yes, SEEN. The final picture: likely, GUESS | No, GUESS | Yes, GUESS | Yes, SEEN (ESP lines do it) | Yes, GUESS |
| Different colour per NPC | Yes, by glow type: 1 clean one, 2 usable | Yes, SEEN that the game does it | Only if we can tell NPCs apart, GUESS | Yes | Yes |
| Half and half | Unknown | No, GUESS | Yes, GUESS | Yes, but blocky | Yes, GUESS |
| Looks | Real body shape | Real body | Real body shape | Capsules | Real body shape |
| Frame time | Low, GUESS | Low, GUESS | Medium to high, GUESS | Medium, GUESS | Medium, GUESS |
| Crash risk | Low to medium | Medium | High | Low | Medium to high |
| Biggest unknown | The final picture | A flat material that is always loaded | Which draws are NPCs | Whether it looks good enough | How the game bends its models |
| Lab can prove | Our logic | Our logic | Little | Nearly all of it | The maths, not the game's data |

No frame time has been measured for any route. The frame time, crash risk and lab rows are all my judgement (GUESS), as is every plain "Yes"
for D and E, which would be our own drawing.

## A. The game's glow

### How it draws

- Each model has a glow type byte (render node `+0x61`). `DrawInstinct` `0x133FF40` draws the shapes. SEEN
- Every shape is drawn into a mask with the **depth test off**, so walls don't cut it (state `+0x370`, built at `0x1290189`). SEEN
- A shader then turns the mask into the picture. It also gets the depth buffer (`mapDepthBufferSRV`, `0x125F744`), so it could still hide parts
  behind walls. SEEN that it gets it. That it doesn't hide them is a GUESS, based on Instinct showing people through walls
- The list of glowing models is made each frame in `0x12AE520`. It checks hidden flags, the camera's view and distance. I found no check for
  walls. SEEN
- The game may still switch off NPCs that are far away or in other rooms. GUESS
- With Instinct off, types 19 to 24 and 28 to 30 still pass (tables `0x12AEF94` and `0x1342588`). SEEN
- The grey Instinct world is a separate function (`0x133F6C0`), so the glow shouldn't bring it along. Separate function SEEN, result GUESS
- The game's "NPC glow" option (`UI_OPTION_GAME_INSTINCT_NPCGLOW`, used at `0x9CF1C1`) and `EDP_AllowInstinctGlow` (`Enums.h:4319`): I didn't
  find where they act. The always-on types skip the flags that hold back the normal NPC types in `0x12AE520`, so they probably ignore both. GUESS

### Colours

- Colours belong to the type, not the NPC. Two colours need two types. SEEN `0x13A3060`
- They are properties of `ZRenderGlobalEntity` (vtable `0x1F869D0`, property table `0x1F6D1A0`): fill, outline, width, vignette, fade speed,
  fade distances. SEEN
- Changing them while playing looks possible: the setters write the value and mark the entity for update (`0x1312EB0`). Setter SEEN, effect GUESS

| Type | Colour property | Used by the game for |
|---|---|---|
| 22 | `m_GlowPlayerInLVA...` (`0x768`) | 47 in a hiding spot, GUESS |
| 23 | `m_GlowPlayerSeenInLVA...` (`0x7A0`) | 47 seen in a hiding spot, GUESS |
| 24 | `m_GlowVSOpponent...` (`0x7D8`) | the old versus mode, GUESS |

- These three are always on, use one mark each and can be recoloured.
- **24 is the clean one.** 22 and 23 switch on `g_nIgnorePlayerMask` (`0x1341B09`, `0x1341D25`). SEEN. So an NPC behind 47 on the screen would
  probably glow through 47's body. GUESS
- The second colour is a trade-off: 22 or 23 (may draw over 47, and changes 47's own hiding glow), or 19, 20, 21 or 29 (drawn twice, and changes the
  glow of objects or cameras).
- **Open:** how a mod reaches the live `ZRenderGlobalEntity`. The SDK doesn't know the class. Changeable colours in the menu depend on this.
- **Open:** what colour and distance these types have in a normal level. If they are zero, nothing shows until we set them.
- Type 28 never gets a colour or range, so it is no use. SEEN `0x13A3060`

### Setting it per NPC

- The game picks an NPC's type in `0x15AEA0` and applies it in `0x15B0B0`, called from 23 places. A type set through the plain route
  (`SetGlowType` pin, `Pins.h:1530`, or slot 81 of the model) is overwritten the next time that runs. SEEN
- **The engine has an override for this.** Slot 75 of `ZLinkedEntity` (`0x11C7A60`) sets a type and remembers the old one. While it is on, the
  game's own updates only change the remembered one (`0x11C7B30`). Slot 76 (`0x11C7AA0`) puts it back. SEEN
- The game uses this itself, for example in `ZCharacterGhostAspect` (`0x304F6F`). If two users set it, the last one wins. SEEN
- The model is at `+0xD0` of the actor (`0x15B0D2`), which is `m_pGeomLinkedEntityInterface` in the SDK (`ZHM5BaseCharacter.h:111`). SEEN

### Limits

- At most 63 marks per frame, nearest first within a priority (`0x1340B40`). Every model part in the list takes its own. An NPC made of several
  linked parts may use several, so the real limit may be well under 63 NPCs. Cap SEEN, parts per NPC GUESS
- Each type has a far distance. Models beyond it are skipped (`0x1340825`). For 22 to 24 it may be short and need raising. Skip SEEN, value unknown
- The game also passes the type to what the NPC holds (`0x15B15B`). The override on the body doesn't, so weapons need their own
  (`ZHM5ItemWeapon` slot 89, `0x704450`). SEEN
- Our type replaces the NPC's normal Instinct colour, so targets and enforcers lose theirs while chams are on. SEEN (one type per model)

### Half and half with the glow

- Types 4, 6, 7, 19, 20, 21, 25 and 29 are drawn twice: the full shape, then only the part that isn't hidden, with a second mark
  (depth state `+0x380`, `0x13411AF`). SEEN
- So the game does tell the visible part from the hidden part, for each pixel. Of these, 19, 20, 21 and 29 are always on. SEEN
- What the shader does with the second mark is unknown. A type has no separate "hidden part" colour, so real green and red on one body is
  doubtful. GUESS

### Cost and risk

- Per NPC: one call when its colour changes. On the graphics card: one extra draw per part, plus the marks. GUESS
- Main crash risk: calling the wrong function after a game update, or an NPC that was just removed. The recorder's check (build, vtable
  address, slot address) fits here too.
- Calling it from the play-mode update should be safe, as the game's own actor code does the same. GUESS

## B. Materials

- A model's material sits on the loaded model part (`ZGeomEntity.h:50`). NPCs with the same model probably share it, so changing that one
  would recolour all of them. Field SEEN, sharing GUESS
- **The game can change one NPC's material.** `ZRenderMaterialEntity` has its own list of models (`0x11D3090`), and
  `ZActorSpreadTransitionOperatorMaterial` (`0x4C1160`, `0x4C1A60`) uses the override code in `0x20DF30`. By the name it is for the spreading
  disease. Code SEEN, purpose GUESS
- One kind of override only replaces a material with the same effect (`0x20DB00` compares them), so the new one can't be just anything. SEEN
- A material shouldn't change the depth test, so nothing shows through walls. GUESS
- We would also need a flat, bright material that is loaded in every level. Unknown.
- Could add a green look to visible NPCs, but can't do the red half. Not worth it alone.

## C. Intercepting D3D12 draws

- The SDK wraps the device and the swap chain (`D3D12Hooks.cpp`). Command lists and pipelines pass straight through
  (`D3D12Device.h:42-54`). We would have to add those hooks. SEEN
- In D3D12 the depth test is baked into the [pipeline state](https://learn.microsoft.com/en-us/windows/win32/direct3d12/managing-graphics-pipeline-state-in-direct3d-12).
  Turning it off means building a second pipeline for every NPC shader.
- A draw call doesn't say which NPC it is. That link would have to be found. GUESS that it is hard
- The hook would run on every draw of every frame, probably on several threads. Mistakes here crash the game or the graphics driver. GUESS
- Most freedom, most work, most risk. A game update can break it.

## D. Own body shapes over the skeleton

- We already have the bones in world space (`SkeletonEsp.cpp`) and can draw triangles (`DirectXTKRenderer.cpp:1261`).
- One colour per NPC through walls: draw without depth. Simple and safe.
- Split per pixel: the SDK can draw against a copy of the game's depth buffer (`DirectXTKRenderer.cpp:297`). Three problems:
  - Depth drawing runs before normal drawing (lines 154-155), so a red shape drawn normally covers the green one. SEEN. Order inside our own
    drawing would need a change.
  - The NPC's own body is in the depth buffer, so a shape inside the body counts as hidden. It must be a bit fatter than the body. GUESS
  - If the game renders at a lower resolution (DLSS, FSR), the depth copy may not match the screen. GUESS
- Skeletons are read for the nearest NPCs only, 12 per frame by default (`docs/reviews/skeleton-esp-impl.md:175`). SEEN
- Looks like a mannequin, not like the NPC.

## E. Redrawing the NPC model ourselves

- The SDK's `DrawMesh` can draw a game model with its own buffers (`DirectXTKRenderer.cpp:1596`), but it knows nothing about bones. NPCs would
  stand in their base pose. SEEN
- We would need the bone weights and base pose of each model, or the game's already bent vertices. Neither has been looked for.
- This is the cleanest way to a real per-pixel split. It has D's depth problems too.

## Visible or blocked

Every one-colour route needs this answer from us.

- Best candidate: ray layer 13 (`docs/reviews/lab-record-impl.md`, "Raycast findings"). It stops at walls but not at glass, NPCs or 47. SEEN in the
  game's table
- It also stops at bushes, probably, so an NPC in a bush would be red. GUESS
- No ray has run in the game. The recorder is installed and its first clip is still to do (`PROJECT.md`, entry 65).
- A few rays per NPC, spread over frames, should be enough. Cost unknown.

## What the lab could prove

| Lab can prove | Lab can't prove |
|---|---|
| Right type for seen, blocked, dead and missing NPCs | That the game draws the glow |
| Colour changes only when it should, no flicker at a wall's edge | How it looks, and through which walls |
| Everything is put back when switched off, on unload and on level change | That 63 marks are enough |
| Menu colours reach the right properties | That the colour change shows up at once |
| The addresses still match the exe | Graphics card cost |
| With recordings: our seen/blocked answer against the F6 to F8 marks | Anything the clip didn't record |

A fake game in the lab only does what we tell it to. A green lab run for route A would mean "our side is right", not "chams work".

## Recommendation

1. **A, the game's glow, one colour per NPC.** Real body shape and the least code.
2. **D, body shapes.** The safe fallback if the glow looks wrong. Almost all of it can be tested in the lab.
3. **E, own model drawing.** Only if a per-pixel split is a must.
4. **C, D3D12 interception.** Only if A, D and E all fail.
5. **B, materials.** Can't show NPCs through walls.

## Cheapest next experiments

**1. The recorder clip (no new code).** Already installed and planned. It shows whether the rays run and whether layer 13 means "seen".

**2. A look at the glow.** This settles the biggest unknown for route A. Two ways:

- **With the SDK's Editor mod, no new code.** Fire `SetGlowType` on an NPC's body model with a `uint8` of 24. The Editor offers `uint8`
  (`Editor.cpp:306`), and the function behind the input reads one byte without checking its type (`0x12D320`). SEEN. That the rest of the way
  works is a GUESS. It lasts until the game next updates that NPC. The Editor is a big mod that hasn't been tried on this setup.
- **With a small probe of our own.** It uses the override, so the glow stays, and it can log. It needs its own task and a review.

Either one needs an OK to install. The lab can't answer this.

**Don't trust "nothing shows" at once.** First read the type's colour and distances, set a bright colour and a long distance, and look again.

With Instinct off:

| Look at | Tells us |
|---|---|
| Type 24, NPC in the open, then behind a wall | Whether route A works at all |
| Fill or only an outline | Whether it counts as chams |
| Head, hair and weapon | Whether all parts glow |
| Type 23, NPC behind 47 on the screen | Whether 23 is usable as the second colour |
| Type 19, NPC half behind a wall | Whether the glow can split |
| After bumping into the NPC (probe only) | Whether the override holds |
| Walking away | The far distance |

If it still doesn't draw through the wall with a bright colour set, go to D.

## Not checked

- The outline shader. It is in the game's data files, not in the exe.
- What several glowing NPCs cost.
- How many parts an NPC has.
- Public sources: searches found nothing useful on Glacier 2 rendering or on `SetGlowType`. The Hitman wiki and two Nexus mod pages didn't load.
