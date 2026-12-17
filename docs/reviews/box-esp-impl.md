# Box ESP: implementation report (Agent 1)

Date: 2026-12-16. Spec: `docs/specs/box-esp.md`. SDK clone branch: `esp`, made from `probe` (local only, never
pushed, no upstream set). Game checked at build time: `HITMAN3.exe` 3.300.1.0, SHA-256 `2856380E…F24F8F` (same as
the probe dump).

## 1. Built / not built

**Built.** Branch `esp` at `92dfec4a`, preset `x64-Release`, incremental build on top of the probe build.

- Command (Git Bash): `PATH="$HOME/.cargo/bin:$PATH" RUSTUP_TOOLCHAIN=nightly cmd //c "C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\build-aim.bat"`
- Result: `BUILD OK`, exit 0. Zero `warning C` lines in the log.
- DLL: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\_build\x64-Release\Mods\AimAssist\AimAssist.dll`
- Not installed. The game folder still has the probe build.

## 2. What I changed

Commit range for Agent 2: `2561117d..92dfec4a` (`probe..esp`) in `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`.

- `Mods/AimAssist/Src/AimAssist.h`: `EspFrame` (fixed array of 100 foot positions, count, timestamp), ESP members.
- `Mods/AimAssist/Src/AimAssist.cpp`: collection on the game thread, ESP window, box drawing on the render thread.
- Nothing else. The probe code paths are unchanged apart from `OnFrameUpdate`, `OnDrawUI` and `OnDraw3D` each
  calling the ESP part first.

Commits: `1636afe6` collection, `29b78247` window, `8a55e67e` drawing, `516e295b` status counts, `92dfec4a`
skip boxes cut off at the screen sides.

### Design

- **Threads.** Same split as the probe. `OnFrameUpdate` (game thread, `eUpdatePlayMode`) reads the player, camera
  and actor array, and copies up to 100 foot positions into an `EspFrame` behind `m_EspMutex`. `OnDraw3D` (render
  thread) copies that frame and draws it. No game pointer leaves the game-thread call. Settings cross threads as
  atomics (on/off, distance) or behind the mutex (colour).
- **Drawing mechanism (spec "Drawing").** Checked against the SDK source:
  - ImGui draw lists: not usable. `ImGuiRenderer::OnPresent` skips all ImGui drawing while F11 hides the UI, and
    `ImGuiRenderer::Draw` fades every main-viewport vertex to 30% alpha while the SDK panel is closed
    ("Fade the main viewport" block). Boxes would be faint during normal play.
  - `ModSDK::OnPresent` (ModSDK.cpp:1323) only runs the DirectXTK renderer, and so every mod's `OnDraw3D`, while
    the UI is visible (upstream commit `3726be64`). No mod callback can draw with F11 down. I stopped and asked;
    the user chose "F11 hides the boxes too" and the spec was updated (notes repo `1043926`).
  - Used: `OnDraw3D` with `IRenderer::DrawLine3D`, full opacity, the path the probe's markers already used
    (they used `DrawText2D`). `IRenderer` has no 2D line, so each edge is a 3D line between world points built to
    project exactly onto the rectangle's corners (section 3).
- **Distance cap** is measured from the player (47), not the camera, so "60 m" means 60 m from 47. The probe's
  distance column is to the camera (2 to 3 m behind 47 in third person), so the two can differ by that much.
- **Order per actor:** entry null check, spatial entity, finite position, squared distance, then `IsAlive`. Stops
  after 100 matches, in array order (no sorting).
- **Stale data.** Frames older than 200 ms are not drawn (the probe uses 500 ms). Shorter so boxes from a
  mission's last update don't show on a loading screen. A game hitch over 200 ms blanks the boxes for that moment.
- **Window.** New menu button "BOX ESP" opens a window: "ESP on" (default off), "Max distance" slider 10 to 200 m
  (default 60, typed values clamped), "Box colour" picker (default red 1, 0, 0, 1). The probe window is separate
  and unchanged. ESP keeps running when its window is closed.
- **Extra (not in the spec):** when ESP is on, the window shows "Alive NPCs in range: N, boxes drawn: M". N is
  what the game thread found (capped at 100), M what the render thread drew. It separates "actor read is wrong"
  from "drawing is wrong" if the test fails. Two atomics, no allocation.
- **Settings are not saved** between game sessions (not in the spec).

## 3. Conventions and math

Stated in comments above `DrawEspBox`, `ScreenPlane` and `ReadRenderCameraAxes` in `AimAssist.cpp`.

- Units: metres. World Z is up (probe dump, report `actor-camera-probe-impl.md` section 9: actors at foot level,
  camera 1.74 m above the player's position on Z).
- Foot = actor position (`m_mTransform.Trans`). Head = foot + (0, 0, 1.8).
- Pixels: `SDK()->WorldToScreen` gives swapchain pixels, x right, y down.
- Box: h = |y_foot − y_head|, w = 0.45·h, centred on (x_foot + x_head) / 2, top/bottom at the two y values.

Derivation of the corner points (the DrawLine3D trick):

1. `DirectXTKRenderer::OnPresent` builds the view matrix as the inverse of rows (right, up, −fwd, pos) from
   `m_Constants.cameraRight/Up/Fwd/Pos` (DirectXTKRenderer.cpp:104-121), so world direction `right` maps exactly
   to view +x and `up` to view +y.
2. So the plane foot + a·right + b·up has constant view depth, and on it the projection is affine:
   pixel = foot_px + a·(px(foot+right) − foot_px).x along x and b·(px(foot+up) − foot_px).y along y.
3. Invert per corner: a = (x − foot_px.x) / ppm_right, b = (y − foot_px.y) / ppm_up. Corner = foot + a·right + b·up.
4. Points on one constant-depth plane: a straight 3D line between two corners projects to the straight pixel line.
5. Checked numerically (Python, scratch script, not in the repo): same view construction, reversed-Z projection
   with jitter, 1,844 random boxes: corners land on their target pixels within 3e-11 px, edge midpoints on the
   pixel segments.

Inputs assumed valid: finite foot position (checked on the game thread), finite `cameraRight/Up` (checked, else no
boxes this frame), |ppm| > 1e-3 px/m (checked, else the box is skipped; no division by near zero). All corners share
the foot's view depth, which is inside the frustum, so the lines are never cut by the near or far plane.

Off-screen: `WorldToScreen` only fails behind the camera (w ≤ 1e-6), not off-screen. So the box is skipped unless
both foot and head pass `IRenderer::IsPointInsideViewFrustum`, and again unless all four corners do (the box is
0.45·h wide, so it can stick out sideways while foot and head are on screen). With both points on screen h ≤ screen height, which
covers the spec's "h > 3 × screen height" skip, so there is no separate check (and `IRenderer` doesn't expose the
screen size). Consequence: an NPC whose box would cross any screen edge has no box (spec: no partial boxes in v1).

## 4. Self-check

| Check | Result |
|---|---|
| Null checks, game thread | `GetLocalPlayer()` ref, its `QueryInterface<ZSpatialEntity>`, `GetCurrentCamera` result, `Globals::ActorManager`, each entry's `ZActor*` (inside `FindActorSpatial`, reused from the probe), each entry's spatial entity. `IsAlive` is only reached when the entry's `ZActor*` is non-null. |
| Null checks, render thread | `Globals::RenderManager`, `m_pDevice`. `p_Renderer` is the SDK's own renderer (`ModSDK.cpp:1102`). |
| Non-finite values | Player and actor positions checked on the game thread; camera axes on the render thread; pixel heights and scales use `!(x >= min)` / `!(fabs(x) > min)` so NaN fails. |
| Loop bounds | Actor loop: `m_nSize` read once; if it exceeds the array's capacity (500) the frame is empty (spec: size out of range, draw nothing); loop stops at `m_nSize` or 100 matches. Draw loop: `m_Count`, only ever incremented below 100. |
| No pointers across frames | `EspFrame` holds `SVector3` values, a count and a time. Nothing else persists. Game pointers live only inside `CollectEspTargets`, render-memory pointers only inside `ReadRenderCameraAxes`. |
| No per-frame allocation | `EspFrame` is a `std::array` on the stack, copied under the mutex. `std::optional` only. No `std::string`, vector or sort in the ESP path. (DrawLine3D writes into the SDK's DirectXTK batch, which is SDK-owned memory.) |
| Files in scope | Only `Mods/AimAssist/Src/AimAssist.h` and `.cpp`. |
| No game-memory writes | None. Reads only. No `GetObjectToWorldMatrix` (it can refresh the game's cache), no `ZString` copies. Game functions called: `GetCurrentCamera` and `IsAlive`, both already called by the probe. No new hooks or registrations: the ESP rides on the probe's existing frame update. |
| Online | Nothing touches the network or online features. |

## 5. Assumptions still unverified

| Assumption | What I rely on | How the in-game test exposes a wrong value |
|---|---|---|
| `IActor::IsAlive` returns false for a dead NPC | Only ever seen returning "alive" (probe dump). | Test step 5: a body keeps its box, and "Alive NPCs in range" doesn't drop after a kill. Spec says stop and report then. |
| `IsAlive` on a pacified (unconscious) NPC | The game has separate `IsDead`, `IsAlive`, `IsPacified`. Unconscious is probably still "alive". | A knocked-out NPC probably **keeps** its box. The spec's decision only covers dead NPCs, so that is not a failure, but tell Agent 0 what you see. |
| `DrawLine3D` works on this install | Used by upstream mods, never run here (the probe drew text only). | "boxes drawn" > 0 but no lines visible. |
| `IsPointInsideViewFrustum` | Built from the same matrices as `WorldToScreen` (`ViewFrustum::UpdateClipPlanes`), never run here. | "boxes drawn: 0" while "Alive NPCs in range" > 0 and NPCs are in view. |
| `m_Constants.cameraRight/cameraUp` | Same fields the SDK builds its view matrix from; that matrix put the probe markers on NPCs. | Boxes that are skewed, not rectangles, or the wrong width. |
| `eUpdatePlayMode` stops in menus, loading, pause | Probe test passed with this assumption. | Boxes on a menu or loading screen. |
| Constant 1.8 m height | Spec, accepted for v1. | Crouched, seated or lying NPCs get boxes that are too tall. Expected. |

## 6. Untested

- Nothing has run in the game. "Built" means it compiles and links with no warnings.
- Everything in section 5.
- Frame rate with ESP on (100 boxes = 400 lines, at most 600 frustum tests and 400 projections per frame).
- 1-pixel line thickness: DirectXTK draws 1 px lines. They may look thin at high resolution.
- Mod unload or reload from the SDK mod menu while ESP is on.
- Windowed mode, DPI scaling, or a swapchain size different from the window.

## 7. Install steps for the user

Not done. I don't touch the game folder unless you say so. Only the mod DLL changed; the SDK DLLs in the game folder
stay as they are (same SDK source as the probe build).

1. Close the game.
2. Copy `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\_build\x64-Release\Mods\AimAssist\AimAssist.dll` over
   `C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail\mods\AimAssist.dll`.
3. Start the game offline as before.

## 8. In-game test script

Offline, a Hitman 1 mission. The spec's list, with specifics in *italics*. Updated after the review fixes
(section 9).

Don't unload or reload AimAssist from the SDK mod menu mid-mission. That's an existing SDK race (review, pre-existing
note), not part of this test.

1. Open the SDK panel (Insert), tick ESP on. Boxes appear on nearby NPCs, feet to head.
   *Click the new "BOX ESP" button in the SDK menu, then tick "ESP on". Next to it: "Alive NPCs in range: N, boxes
   drawn: M". N counts every alive NPC in range, on screen or not, up to 500. M counts boxes drawn: only NPCs fully on
   screen, at most 100.*
   *Stop-and-report check: hold the camera still. Every NPC in range that is fully on screen must have a box. If some
   are missing while the camera is still, stop and report it (it would mean the box corner math is off, not a timing
   issue).*
2. Move the distance slider down: far NPCs lose their boxes at the set distance.
   *Distance is from 47, not the camera. N drops as you lower it.*
3. Change the colour: boxes change colour.
   *Click the "Box colour" swatch for the picker.*
4. Press Insert to close the SDK panel: boxes still draw. Press F11: boxes hide along with the SDK UI. Press F11
   again: they come back.
   *Boxes stay full strength with the panel closed; the windows fade, that's the SDK. If you have never pressed F11
   before, the SDK first shows a warning dialog: tick the box and press Continue.*
5. Pacify or kill an NPC: its box disappears. A body on the floor has no box.
   *First lower the distance slider until N is small, a handful, so a change of one is easy to see. Keep your target
   inside that distance. Then use a kill for the pass/fail check: N should drop by one. If the body keeps a box, stop
   and report it (that means `IsAlive` is wrong). A knocked-out NPC will probably keep its box; just note what you
   see.*
6. Turn away: boxes for NPCs behind you vanish, no flicker or stray boxes at screen edges.
   *An NPC whose box would cross a screen edge has no box until it's fully on screen. That's the v1 rule,
   not a bug.*
7. Frame rate looks the same with ESP on and off.
8. Return to the main menu and load another mission: no crash, no boxes on menus.
   *For up to 0.2 s after play stops, the last boxes can still show (accepted, review F3).*
9. Fast pans (review F2). With boxes on, swing the camera fast left and right.
   *Pass: boxes stay rectangles that hug the NPCs. Some may blink out for a moment and M may dip during the pan; that
   is the new corner check doing its job. Fail: a box that shears, leans or changes shape during the pan and snaps
   back when you stop. Report that.*
10. Crowd at 200 m (review F1). Go somewhere crowded and set the slider to 200 m.
    *N can now go well above 100. NPCs in view must have boxes, up to 100 drawn. Fail: N is large, M is below 100,
    and NPCs fully in view have no box. Report N and M.*

If something fails, note N and M from the ESP window: N wrong means the actor read, M = 0 with NPCs in view means
the frustum test, the projection or the corner check, M > 0 with nothing visible means the line drawing.

## 9. Review fixes

Date: 2026-12-16. Fixes for Agent 2's review (`docs/reviews/box-esp.md`, verdict FIX THEN OK): F1, F2 and F5 in
code, F4 in the test script (section 8), F3 noted in the spec only. Nothing was run in the game.

**New commit range: `92dfec4a..cfaf2fb9`** on SDK branch `esp` (local only, not pushed). Full ESP range is now
`2561117d..cfaf2fb9` (`probe..esp`).

| Commit | Finding |
|---|---|
| `397c432e` | F5: only take the distance slider value if it's finite |
| `ad2e07d9` | F1: keep every alive NPC in range, cap boxes drawn at 100 |
| `cfaf2fb9` | F2: re-project each corner, drop the box if one lands more than 1 px off |

**Build.** Same command as section 1, run after each fix, so every commit builds on its own. Each time: `BUILD OK`,
exit 0, zero `warning C` lines. DLL at the same path as section 1. Not installed; the install steps in section 7
still apply.

### F1: cap on boxes drawn, not candidates

- `AimAssist.h`: new `c_EspMaxTargets = 500`. `EspFrame::m_FootPositions` is now `std::array<SVector3, 500>`.
  `c_EspMaxBoxes = 100` is now only the draw cap. A `static_assert` in `AimAssist.cpp` checks that 500 equals the
  capacity of `ZActorManager::m_activatedActors` (`TMaxArray<TEntityRef<ZActor>, 500>`), so the build breaks if the
  SDK ever changes it.
- `CollectEspTargets`: same order (entry, spatial entity, finite position, squared distance, then `IsAlive`), same
  empty frame when `m_nSize` is above capacity. It now keeps every alive actor in range. The bound on the write index
  stays, now `m_Count < m_FootPositions.size()`.
- `DrawEspBoxes`: the loop stops once 100 boxes are drawn. Actors that are off screen or rejected no longer use a slot.
- "Alive NPCs in range" now shows the real count, up to 500.
- Cost of the bigger frame:
  - `EspFrame` is 6,016 bytes. It is copied whole under `m_EspMutex` twice per frame: the game thread stores it and
    the render thread copies it out. Each local `EspFrame` also zero-fills its 500 `SVector3`, outside the lock.
  - Measured with a scratch benchmark (MSVC `/O2`, same struct layout, this PC, warm cache, no contention): lock plus
    copy 60 ns; the whole store or copy path including the zero-fill about 0.2 µs. About 0.4 µs per frame in total,
    under 0.01% of a 16.7 ms frame. The lock is held about 60 ns on each side. A cold cache would cost a few times
    more, still around a microsecond. So I kept the whole-struct copy and did not switch to copying `m_Count` entries.
  - The game thread now calls `IsAlive` on every actor in range, not just until 100 are found.
  - The render thread now walks up to 500 entries. An off-screen actor is dropped after 1 or 2 frustum tests. The
    worst case is 500 actors on screen that all fail at the last corner (for example a frame where F2 rejects
    everything): 500 x (6 frustum tests + 8 projections), small matrix-vector products, tens of microseconds.
  - Stack: 6 KB more per `EspFrame` local (one on each thread). The `AimAssist` object grows by 6 KB. No heap.

### F2: re-project the corners

- New `c_EspMaxCornerErrorPixels = 1.f` and `LandsOnPixel`. It projects a corner with `SDK()->WorldToScreen` and
  fails if the projection fails or the corner lands more than 1 px from its target pixel. Euclidean distance:
  `dx² + dy² <= 1²`, which is false for NaN, so NaN fails too.
- `DrawEspBox`: the four target pixels, (cx − hw, top), (cx + hw, top), (cx + hw, bottom) and (cx − hw, bottom), now
  sit in an array next to the corners. Each corner must pass the frustum test (as before) and `LandsOnPixel`, or the
  box is skipped before any `DrawLine3D`. That is 4 extra projections per box, fixed arrays on the stack, no
  allocation.
- Why this catches the race: `DrawLine3D` rasterises with the same `m_View` and `m_Projection` that `WorldToScreen`
  uses (`DirectXTKRenderer.cpp:118-121`, `133-134`). So the re-projection shows where the corner is really drawn,
  whatever happened to the camera constants between the SDK's read and ours. Any 3D segment in front of the camera
  projects to a straight segment. With all four corners within 1 px, the drawn box is the intended rectangle to
  within 1 px. A rejected box still counts in N but not in M.
- Margin for 1 px. I used a scratch Python script (not in the repo) that does the same float32 steps as the C++: the
  SDK's view built from (right, up, −fwd, pos) with a float32 inverse, a reversed-Z infinite projection with random
  jitter, `WorldToScreen`'s viewport mapping, `MakeScreenPlane`, `ToWorld` and the corner check. Each row is 3,000
  drawn boxes, with NPCs 1.5 to 200 m away and a vertical FOV of 35 to 70°.

  | Case | Worst corner error | Boxes rejected |
  |---|---|---|
  | Still camera, 1920x1080, camera within 0.5 km of the origin | 0.022 px | 0 |
  | Still camera, 1920x1080, within 2 km | 0.084 px | 0 |
  | Still camera, 1920x1080, within 5 km | 0.360 px | 0 |
  | Still camera, 3840x2160, within 0.5 km | 0.045 px | 0 |
  | Still camera, 3840x2160, within 2 km | 0.125 px | 0 |
  | Still camera, 3840x2160, within 5 km | 0.354 px | 0 |
  | Axes read after a 0.5° camera turn, 1920x1080 | 5.1 px | 60 |
  | Axes read after a 3° turn | 22.5 px | 608 |
  | Axes read after a 10° turn | 82.3 px | 1,885 |

  A still camera never trips the guard, which matches Agent 2's 0.027 and 0.36 px. With the race, only boxes with a
  corner more than 1 px off are dropped; every box that passes is correct to within 1 px by construction. Small, far
  boxes near the screen centre move least, which is why a 3° turn drops only about a fifth of them.
- The handoff's stop condition ("corners disagree by more than a pixel with a still camera") can't be checked here,
  because nothing runs in the game. It is in the test script as a stop-and-report item (section 8, step 1). One way
  it could fire: Agent 2 noted that a projection skew term (P01 = 0.05) would give 3.7 px, which would trip the guard
  on every box. The game's projection was never dumped. In that case boxes would be missing with the camera still,
  and that is exactly what step 1 now asks the user to report.

### F5: finite slider value

`DrawEspWindow` stores into `m_EspMaxDistance` only when `SliderFloat` returns true and `std::isfinite` holds for the
value. Otherwise the previous value stays.

### F3 and F4

- F3 is not fixed, as the handoff says. `c_EspFrameMaxAge` stays 200 ms. The spec's edge-case table now says the last
  boxes can linger up to 200 ms after play stops, and its cap line says the 100 cap counts boxes drawn (notes commit
  `ea9840c`).
- F4: section 8 is updated in place. It adds the slider-down step before the kill check, the fast-pan check (F2),
  the crowd check at 200 m (F1), the 200 ms note, the still-camera stop-and-report item and the "don't unload or
  reload AimAssist mid-mission" note.

### Self-check (at `cfaf2fb9`)

| Check | Result |
|---|---|
| Null checks, game thread | Unchanged: the `GetLocalPlayer()` ref, its `QueryInterface<ZSpatialEntity>`, the `GetCurrentCamera` result, `Globals::ActorManager`, each entry's `ZActor*` (in `FindActorSpatial`), each entry's spatial entity. `IsAlive` is only reached with a non-null `ZActor*`. |
| Null checks, render thread | Unchanged: `Globals::RenderManager`, `m_pDevice`. `LandsOnPixel` only calls `SDK()->WorldToScreen`, the call `DrawEspBox` already used, which returns false while the renderer isn't set up. |
| Non-finite values | As before, plus: the slider value is checked finite before it is stored (F5), and `LandsOnPixel` fails on NaN. |
| Loop bounds | Actor loop: `m_nSize` read once; above capacity (500) the frame is empty; the loop stops at `m_nSize` or when the frame is full (`m_FootPositions.size()`, 500, `static_assert`ed equal to the array capacity). Draw loop: `m_Count` (at most 500 by construction) and at most 100 boxes drawn. Corner loops: `std::size` of a 4-element array. |
| No pointers across frames | Unchanged: `EspFrame` holds values only (`SVector3`, a count and a time). |
| No per-frame allocation | Unchanged: `std::array` and C arrays on the stack, no heap, no `std::string`, vector or sort in the ESP path. |
| Locking | Unchanged scopes. No game call and no draw call with `m_EspMutex` held. |
| Files in scope | Only `Mods/AimAssist/Src/AimAssist.h` and `AimAssist.cpp` (`git diff --stat 92dfec4a..cfaf2fb9`: +51, −18). |
| No game-memory writes | None. No new game calls: still only `GetCurrentCamera` and `IsAlive`. `WorldToScreen` is SDK-side math on the SDK's own matrices. |
| Online | Nothing touches the network or online features. |
| Commits | 3 commits, all signed (`G`), no trailers. Not pushed: no remote-tracking branch contains `cfaf2fb9`. |
| Behaviour kept | Defaults (ESP off, 60 m, red), F11, the probe window and its code paths, the thread split, the 200 ms window. |

### Still untested

- Nothing has run in the game. "Built" means it compiles and links with no warnings.
- Everything in section 5 still stands, `IsAlive` on a corpse first of all.
- Whether the F2 guard ever fires in the game. If the game never rewrites the camera constants during Present, it
  never will. If it does, M dips during fast pans (step 9).
- The still-camera case on the real projection (step 1). The simulation used a standard projection without skew.
- A crowd of more than 100 alive NPCs in range (step 10), and frame rate with up to 500 candidates (step 7).
- The copy cost was measured with a synthetic benchmark, not in the game.

## In-game results (2026-12-16)

Installed the `aimtest` build (2,082,304 bytes, 15:27) over the probe DLL; old probe saved as `Retail\AimAssist.dll.bak-probe`.
User test, offline, distance slider lowered:

- Box ESP works. User's words: "everything works perfectly". Boxes sit on NPCs.
- One reading of the ESP window: Alive NPCs in range 12, boxes drawn 6. So N > M as expected (the rest were off screen).
- Not reported: dead-NPC box behaviour (`IsAlive` on a corpse), F1/F2 behaviour, the 200 m crowd case (needs N > 100).
  Treat these as unconfirmed, not failed.
- `DrawLine3D` and `IsPointInsideViewFrustum` clearly work on this install (boxes drawn and visible).
- Update (user, later 2026-12-16): dead NPCs do lose their box. `IsAlive` on a corpse is confirmed working.
