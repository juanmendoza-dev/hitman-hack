# Chams range

2026-12-30. Small change. Wanted after the Active track test: chams cost too much performance, and they have no
distance setting while the other ESP features do.

## Today

- `Chams::c_Range` is a fixed 100 m from the camera, with 5 m of slack at the edge.
- The nearest 62 NPCs in view are drawn (`SplitDraw::c_MostDrawn`).
- Each drawn shape costs extra full-screen passes on the graphics card. Never measured in the game.

## What it does

- A slider **Range** under Chams on the Visuals page, like the skeleton's Range: 5 to 100 m, default 100 m.
- Only NPCs within it glow. Farther ones have the game's normal look.
- Greyed out when chams are off. Saved in `aimassist.ini`. "Reset UI settings" puts it back to 100 m.
- Moving it while chams are on takes effect at once, with the same 5 m of slack.
- Distance is from the camera, as today. Independent of the ESP's Max distance, and works with ESP off.
- Active track lines are not affected.

## Approaches

1. **Own Range slider (picked).** Chams often should be shorter than tracers and boxes, because they cost the most.
2. Reuse the ESP's Max distance. No new control, but it cuts tracers too.
3. A "nearest N NPCs" slider. Caps the cost directly, but which NPCs glow is hard to predict.

No minimum distance: no other setting has one, and the near NPCs are the ones wanted.

## Not in this

- Switching the draw hook, `SplitDraw`, or the 62 limit.
- Saving settings that aren't saved today.

## Check

- With one or no NPC in range, no false warning on screen (`ChamsSwitch::FindWarning`).
- Dragging the slider doesn't flood the log or leave a mark on an NPC that is out of range.

## Done when

In a crowd with chams on: 100 m looks as today, 20 m colours only near NPCs, and the frame rate at 20 m is better.
Write down the fps at 100 m, 20 m and chams off, same spot.
