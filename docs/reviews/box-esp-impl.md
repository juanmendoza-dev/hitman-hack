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

Offline, a Hitman 1 mission. The spec's list, with specifics in *italics*.

1. Open the SDK panel (Insert), tick ESP on. Boxes appear on nearby NPCs, feet to head.
   *Click the new "BOX ESP" button in the SDK menu, then tick "ESP on". Next to it: "Alive NPCs in range: N, boxes
   drawn: M". M counts only NPCs fully on screen.*
2. Move the distance slider down: far NPCs lose their boxes at the set distance.
   *Distance is from 47, not the camera. N drops as you lower it.*
3. Change the colour: boxes change colour.
   *Click the "Box colour" swatch for the picker.*
4. Press Insert to close the SDK panel: boxes still draw. Press F11: boxes hide along with the SDK UI. Press F11
   again: they come back.
   *Boxes stay full strength with the panel closed; the windows fade, that's the SDK. If you have never pressed F11
   before, the SDK first shows a warning dialog: tick the box and press Continue.*
5. Pacify or kill an NPC: its box disappears. A body on the floor has no box.
   *Use a kill for the pass/fail check: N should drop by one. If the body keeps a box, stop and report it (that
   means `IsAlive` is wrong). A knocked-out NPC will probably keep its box; just note what you see.*
6. Turn away: boxes for NPCs behind you vanish, no flicker or stray boxes at screen edges.
   *An NPC whose box would cross a screen edge has no box until it's fully on screen. That's the v1 rule,
   not a bug.*
7. Frame rate looks the same with ESP on and off.
8. Return to the main menu and load another mission: no crash, no boxes on menus.

If something fails, note N and M from the ESP window: N wrong means the actor read, M = 0 with NPCs in view means
the frustum test or projection, M > 0 with nothing visible means the line drawing.
