# Active track: tracers that show when a head is open

Status: asked for by the user 2026-12-29. Offline / single-player only.

## Why

With up to 100 tracers on screen the user can't tell which NPC is ready to shoot.

## What the user gets

A picker **Active track** under Tracers on the Visuals page: **Off** (default), **Aimed**, **Everyone**. Saved like the
tracer setting. Greyed when ESP or Tracers is off.

- **Aimed:** only the aimbot's locked NPC is tracked. Its tracer takes the chams "Colour seen" when the head is open and
  "Colour hidden" when it isn't. All other tracers keep the box colour. No lock: nothing changes.
- **Everyone:** every tracer is coloured that way, and the locked NPC's line is thicker.
- **Off:** tracers as today.
- Works with chams off too; it only borrows their two colours.

## "Head is open"

A line of sight from the camera to the head, asked of the game (not read off the chams, which are drawn per pixel on
the graphics card).

- Walls and solid objects: not open. Another NPC in the way: not open, as the chams show it. Glass: open.
- A head that can't be read or a ray that can't be cast: the line keeps the box colour. Never show "open" on a guess.
- It can disagree with the chams near glass, fences and planters. A ray-based check was once wrong at a black planter
  (PROJECT.md entry 89; the cause was a guess). Test that spot.

## How it fits

- The recorder's `Mods/Recorder/Src/RayCaster.{h,cpp}` makes the game's ray call and has run in the game. Share it, don't
  copy it. Game thread only, from the play-mode update; release after the last ray.
- The layer is the builder's choice, from `docs/reviews/lab-record-impl.md` (the layer table) and the recordings.
  None of them may match every rule above; say which rule is missed. Glass has never been tested on any layer.
- **Cost:** the locked NPC every update. In Everyone mode spread the others so each is refreshed at least about every
  100 ms. Measure what one ray costs and state the budget.
- Results are kept by NPC id, never by pointer, and dropped on death, level change and lock change.
- The menu preview and `mod-menu` get the new control.

## In-game test (offline)

1. ESP and Tracers on, Active track on Aimed. Lock an NPC in the open: their line turns the seen colour.
2. They walk behind a wall: the line turns the hidden colour without a noticeable delay.
3. Same with only an arm showing: hidden.
4. Behind glass, a fence, the black planter and another person: note the colour each time.
5. Everyone: a crowd at long range. Right colours, and does it stutter?
6. Off: all lines back to the box colour. Restart the mission and check again.

## Done means

Build OK, lab green, report in `docs/reviews/active-track-impl.md` with self-check and untested list. Not installed.
