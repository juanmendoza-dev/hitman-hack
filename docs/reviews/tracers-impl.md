# Tracers: implementation notes

Branch `tracers` off `spin` (`fdf092c3`), worktree `ZHMModSDK-headbone`, pushed to `mine`. Only `Mods/AimAssist`
changed. **Built, and the maths tested off-game. Never run in the game, not installed.**

`BUILD OK`, no compiler warnings (the `binrw` notice comes from a Rust dependency, not from this change).
`AimAssist.dll`: 2459648 bytes, SHA-256 `bfb27fa3...b40002`.

## What was built

- **Tracers** checkbox on the ESP tab, off by default. Saved as `tracers` in section `esp` of `mods/AimAssist.ini`.
  "Reset UI settings" unticks it.
- `DrawTracers` (`AimAssist.cpp`), called from `DrawEspBoxes` after the boxes. It uses the frame and colour the boxes
  just used, so it has the same NPCs, range, colour and hiding rules.
- `EspFrame` also carries each NPC's squared distance. The order of the NPCs is unchanged, so the boxes are too.
- `TracerMath.h`: where a line ends. No SDK types, so `tools/tracers` tests this very code.

## Behind the camera

**`DrawLine3D` clips correctly, but that doesn't help.** It passes both ends to the GPU unchanged
(`DirectXTKRenderer.cpp:1029-1049`), and the GPU clips at the near plane. This is from reading the code, not from a test
in the game. The visible part would point the right way, but it is off the screen:

- Take an NPC at `(r, u, f)`: metres right, up and forward of the camera. `T = tan(fovY / 2)`.
- A line from the bottom centre leaves it in the direction `(r, u + T * f)` on screen.
- Behind the camera `f < 0`, and feet are normally below it, so `u < 0`. The line goes down, and it already starts at the
  bottom. Nothing shows. The same goes for an NPC close in front with their feet cut off.

**So the end point is worked out instead.** With `x = r * m11` and `y = u * m22` (the projection's scales):

1. `f > 0` and both `|x|` and `|y|` at most `0.995 * f`: on screen. The line ends at the foot's own world position.
2. Otherwise the line ends on the screen edge, at `(x, y)` scaled until the larger one is 0.995. There is no division by
   `f`. That division is what mirrors left and right behind the camera.
3. For `f <= 0`, `u` is first lowered to `-|height difference|` if it is above that. Without this, looking up would send
   an NPC behind you to the top of the screen, as if they were ahead.

Both ends of an edge line are 1 m in front of the camera. The end slides smoothly as an NPC leaves the screen and passes
behind. Exception: an NPC whose feet are above the camera can make it jump when they pass exactly 90 degrees.

## Off-game test (`tools/tracers`, output in `tracer_test_output.txt`)

- A million random cameras and NPCs against a separately written camera. On screen exactly when that camera says so,
  otherwise always the NPC's own side, and never the upper half when behind.
- Full turns at five pitches, NPC below the camera: no jump.
- Not covered: the SDK's matrices, `DrawLine3D`, and the choice of the nearest 100.

## Self-check

| Check | Answer |
|---|---|
| Null checks | Render manager and device. Camera values must be finite, scales above 0 |
| Loop bounds | NPC count limited to the array size, lines to 100 |
| Cap | `nth_element` over a 500-entry index array on the stack, only above 100 NPCs |
| Game pointers kept between frames | None |
| Allocation or extra actor scan per frame | None in this code |
| Hooks, SDK changes, writes to game memory | None |
| Files | `AimAssist.cpp`, `AimAssist.h`, `Ui.cpp`, `Ui.h`, new `TracerMath.h` |

## Good to know

- **An NPC almost straight behind gets a short line along the bottom edge, or none.** Their direction is the bottom
  centre, which is where the lines start.
- "ESP on" is not remembered between launches (it never was). Tracers stays ticked, but shows nothing until ESP is on.
- A line can show without a box: the boxes skip NPCs that are partly off screen.

## Untested

- Everything in the game: how it looks, the frame rate, the saved setting.
- That the camera constants still match the SDK's matrices when the lines are drawn. The boxes check this per corner,
  the tracers don't. If it were off, the lines would shake or leave the bottom centre while the camera moves.

## Test steps (offline)

Ask Agent 0 to install it first.

1. ESP on, Tracers on. Every boxed NPC has a line ending at their feet.
2. Turn so an NPC is off to the left, then the right. Their line goes to that side of the screen.
3. Turn your back on one NPC, clearly to your left rear, not straight behind. The line goes left. Repeat on the right.
4. Same as 3 while looking up. The line must not go to the top of the screen.
5. Look up and down, and run while turning. The lines stay attached to the bottom centre and don't shake.
6. Move Max distance down and up. Lines go and return with the boxes.
7. Kill an NPC. Their line goes.
8. Press F11, then pause. Lines hide with the boxes.
9. Untick Tracers: only boxes. Untick ESP: nothing.
10. In a crowd at 200 m, compare the frame rate with Tracers on and off.
11. Leave Tracers ticked and restart the game. It is still ticked; tick ESP on and the lines show.
