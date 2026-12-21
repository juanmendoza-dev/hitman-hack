# ESP tracers

Status: requested by the user 2026-12-21. Offline / single-player only. Drawing only.

## What the user gets

A **Tracers** checkbox on the ESP tab. Ticked, one line runs from the bottom centre of the screen to the feet of every
NPC in range. It works like the box ESP and is meant to be used with it.

## Behaviour

- **Same NPCs as the boxes:** every alive NPC within the ESP **Max distance** slider (10 to 200 m). That slider is the
  radius. No second slider. Dead NPCs lose their line, as they lose their box.
- **Off screen and behind the camera:** the line still draws and runs out to the screen edge in that NPC's direction,
  so the user can tell where they are. This is the main difference from the boxes, which skip these NPCs.
- **Colour:** the box colour. 1 px, like the boxes.
- **Needs "ESP on".** With ESP on, boxes stay as they are and tracers are extra. Off by default, remembered between
  launches like the other UI settings.
- **Cap:** 100 lines, nearest first. With more NPCs than that, the far ones get no line.
- Hidden whenever the boxes are hidden: F11, menus, loading, pause, a frame older than 200 ms.

Not in scope: a line to only the nearest NPC, filtering guards from civilians, per-NPC colours, thickness, choosing
where the lines start.

## How it fits the code

`Mods/AimAssist/Src`, on branch `spin`:

- Actors: the existing `EspFrame` from `UpdateEspFrame` (`AimAssist.cpp`). No new actor pass, pointer or offset. The
  nearest-first cap needs the distance, which `ActorSample::m_PlayerDistanceSquared` already has.
- Drawing: `DrawEspBoxes` / `DrawEspBox`. There is no 2D line call, only `IRenderer::DrawLine3D`, so the screen anchor
  has to be a world point just in front of the camera. `ScreenPlane` and `RenderCameraAxes` already do that kind of
  conversion for the box edges.
- The behind-the-camera case is the only hard part. `WorldToScreen` fails there. Check whether `DrawLine3D` clips such a
  line correctly at the near plane (read the SDK's `DirectXTKRenderer`); if it doesn't, clip it in camera space and
  show the maths. A line pointing the wrong way is worse than none.
- UI: `DrawEspControls`, plus the ESP settings in `Ui.cpp` load, save and reset.

## Review

Agent 2 skipped: drawing only, on actor reads already confirmed in game. Agent 1 self-checks.

## In-game test (offline)

1. ESP on, Tracers on. Every boxed NPC has a line ending at their feet.
2. Turn so an NPC is off to the left, then the right. Their line goes off that side of the screen.
3. Turn your back on one NPC standing to your left rear. The line points left, not right.
4. Look up and down. The lines stay attached to the bottom centre.
5. Move Max distance down and up. Lines disappear and return with the boxes.
6. Kill an NPC. Its line goes.
7. Untick Tracers: only boxes. Untick ESP: nothing.
8. Watch the frame rate in a crowd at 200 m.

## Done means

Builds clean, self-check and untested list in `docs/reviews/tracers-impl.md`, and the user sees steps 1 to 8 pass.
