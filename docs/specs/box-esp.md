# Spec: box ESP

Status: approved by the user 2026-12-16 (2D box, defaults below). Written by Agent 0.

## What it does

Draws a 2D rectangle around every living NPC within a distance cap, on top of the game, offline only. Reuses the
probe's reads (confirmed on game 3.300.1.0, `docs/reviews/actor-camera-probe-impl.md` section 9). No writes to game
memory.

## Decisions

- Box type: 2D screen rectangle. Not 3D (NPC orientation is unverified and it costs more).
- Distance cap: default 60 m, slider 10 to 200 m.
- Dead NPCs: no box. `IsAlive` has only been seen returning "alive". Agent 1 must make the in-game test cover a
  corpse (see test). If `IsAlive` turns out wrong, stop and report, don't work around it silently.
- Colour: one colour picker, default red (1, 0, 0, 1).
- Window: one ImGui window with ESP on/off, colour, distance slider. Default ESP off. The probe window stays as is
  and keeps working.
- Aimbot controls are out of scope (own spec later).

## Box geometry

- Actor position from `m_mTransform` is **foot level**. Z is up (confirmed by dump: camera Z is 1.74 m above player
  foot Z).
- Bottom point = actor position. Top point = actor position + (0, 0, 1.8). Constant height, so crouched, seated or
  ragdolled NPCs get a box that is too tall. Accepted for v1.
- Project both with `SDK()->WorldToScreen`. If either fails (off-screen or behind camera), skip the actor. Don't
  clip partial boxes in v1.
- Height h = |y_bottom - y_top|, width w = h * 0.45. Rectangle centred on the x of the two points. Skip if h < 2 px
  or the box is absurdly large (h > screen height * 3).
- Agent 1 must state units and the up axis in a comment and in the report.

## Drawing

- `IRenderer` has no 2D rectangle call (only `DrawText2D` and 3D primitives). Agent 1 must find a mechanism that
  draws a 2D rectangle. Candidate: the ImGui foreground or background
  draw list. Check which SDK mod hook runs every frame on the right thread and verify the choice against the SDK
  source. If no safe option exists, stop and ask the user.
- Changed 2026-12-16 (user decision): boxes are **not** required to draw with the SDK UI hidden (F11). The SDK
  turns off all mod drawing while F11 hides the UI (`ModSDK::OnPresent`, upstream commit `3726be64`), so that would
  need an SDK patch or our own Present hook. Boxes draw while the UI is visible, including with the panel closed
  (Insert). F11 hides them along with the UI.
- Chosen by Agent 1 (2026-12-16, report `docs/reviews/box-esp-impl.md` section 3): `OnDraw3D` with
  `IRenderer::DrawLine3D`. Each edge is a 3D line between points on the plane through the foot spanned by the
  render camera's right and up axes, placed so they project exactly onto the rectangle's corners. The ImGui draw
  lists were rejected: F11 hides them too, and the SDK fades them to 30% alpha while the SDK panel is closed.
- Draw only when ESP is on and the game is live (`no game update` states from the probe mean skip drawing).

## Edge cases (none may crash)

| Situation | Behavior |
|---|---|
| Menu, loading, paused | Draw nothing. The last boxes can linger up to 200 ms after play stops (accepted, review F3). |
| No player or no camera | Draw nothing. |
| Actor array null or size out of range | Draw nothing. Bound loops by the real array size (500 max). |
| Actor null, spatial entity null, non-finite position | Skip that actor. |
| Actor dead | Skip. |
| Behind camera or off-screen | Skip. |
| Scene unload mid-frame | Re-read everything each frame. Keep no pointers across frames. |

## Performance rules

- One pass over `m_activatedActors` per frame.
- Distance check first, in squared distance, before any `IsAlive` call or projection.
- No heap allocation and no sorting in the per-frame path. No `std::string` or vectors built per frame.
- Hard cap on boxes drawn per frame (default 100), counted after the on-screen tests. Collection keeps every alive
  actor in range, up to the array's 500 (review F1).

## Constraints

- Touch only `Mods/AimAssist/**` on a new SDK branch `esp`, branched from `probe`. Base SDK stays `a3e3621f` unless
  the user moves it to `d5aa0173` first (decision still open, `PROJECT.md`).
- No new dependencies, no network, no install into the game folder.
- Offline only. Nothing here may touch online features.

## Agent 2

Needed: new per-frame array walk, vtable call (`IsAlive`) on a path not yet tested against corpses, and draw code
running every frame. Scope the review to the `esp` branch diff against `probe`.

## Done means

- Builds clean, `x64-Release`.
- Agent 1 report has the self-check (null checks per pointer, loop bounds, no cross-frame pointers, no per-frame
  allocation, files within scope, no game-memory writes).
- User test passes in-game, offline.

## In-game test (user, Hitman 1 mission, offline)

1. Open the SDK panel (Insert), tick ESP on. Boxes appear on nearby NPCs, feet to head.
2. Move the distance slider down: far NPCs lose their boxes at the set distance.
3. Change the colour: boxes change colour.
4. Press Insert to close the SDK panel: boxes still draw. Press F11: boxes hide along with the SDK UI. Press F11
   again: they come back.
5. Pacify or kill an NPC: its box disappears. A body on the floor has no box.
6. Turn away: boxes for NPCs behind you vanish, no flicker or stray boxes at screen edges.
7. Frame rate looks the same with ESP on and off.
8. Return to the main menu and load another mission: no crash, no boxes on menus.
