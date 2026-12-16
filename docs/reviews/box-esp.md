# Box ESP: review (Agent 2)

Date: 2026-12-16. Reviewed `git diff 2561117d..92dfec4a` (`probe..esp`) in the SDK clone against
`docs/specs/box-esp.md` and Agent 1's report `docs/reviews/box-esp-impl.md`. Line numbers are at `92dfec4a`.
Nothing was built, installed or run. The SDK clone was only read.

The diff range matches the branch: `esp` is at `92dfec4a`, `probe` at `2561117d`, the merge base is `2561117d`, and
the diff touches only `Mods/AimAssist/Src/AimAssist.h` and `AimAssist.cpp` (+315, -1). Nothing in it touches online
features.

**Verdict: FIX THEN OK**

No Critical or High findings. I found no crash path, no data race and no game-memory write in the diff, and the
corner math is right. Two Medium items should be fixed before the in-game test: F1, where the box cap can hide NPCs
that are in view, and F2, a cheap guard against skewed boxes. The Lows can ride along.

## Findings

| ID | Severity | File:line | Failure scenario | Fix |
|---|---|---|---|---|
| F1 | Medium | `AimAssist.cpp:244`, `AimAssist.h:42-49` | The 100 cap counts candidates on the game thread, before any frustum test, in array order. The spec caps boxes *drawn*. With more than 100 alive NPCs within the distance cap (likely at 200 m on any big map, since the dump had 337 actors, and possible at 60 m in a crowd), NPCs behind or beside the camera fill the 100 slots. Visible NPCs later in the array get no box while far fewer than 100 are drawn. A missing box reads as "nobody there". | Size `EspFrame` to the actor array capacity (500 x 12 B, still fixed and on the stack) and apply the 100 cap in `DrawEspBoxes` to boxes actually drawn. |
| F2 | Medium | `AimAssist.cpp:502-503` (used at 575, 586-591) | The mod reads `m_Constants.cameraRight/Up` a second time and assumes they equal the values `DirectXTKRenderer::OnPresent` built `m_View` from (`DirectXTKRenderer.cpp:105-115`). Nobody has checked whether the game rewrites these constants from another thread during Present. If it does, the plane is no longer at constant view depth and the corners miss their targets. In my float32 simulation that is 13 px for a 3° camera turn between the two reads and 45 px for 10°: a skewed box that still looks plausible, during fast pans. | After building the corners, re-project each with `WorldToScreen` and skip the box if any corner is more than about 1 px off its target. That turns a silent skew into a visible "boxes drawn" < "in range". |
| F3 | Low | `AimAssist.cpp:39`, `768` | When play mode stops (pause, loading, menu), the last frame is still drawn for up to 200 ms. The spec says "draw nothing" there. With the camera constants changing under it (loading camera), a few frames of wrong boxes can flash. | Accept it and note it in the spec, or shorten the window to about 100 ms. A clean fix needs a play-mode signal on the render thread, which the SDK doesn't provide. |
| F4 | Low | `AimAssist.cpp:778`, `687-688`; report section 8, step 5 | "Alive NPCs in range" is the candidate count, capped at 100, and it includes NPCs off screen. Test step 5 says "N should drop by one" after a kill. If N sits at 100, it won't drop, so the `IsAlive` pass/fail check passes or fails for the wrong reason. | In the test script, lower the slider until N is below 100 before the kill check, or show "100+" when the cap is hit. |
| F5 | Low | `AimAssist.cpp:692-699` | Hardening only, probably unreachable. If a NaN ever reached `m_EspMaxDistance`, `offset² > NaN` would always be false, so the distance cap would be off and `IsAlive` would run on every actor. Recent ImGui filters Ctrl+click entry on float sliders to number characters, and `AlwaysClamp` pins ±inf to 10 or 200, so typing one in is unlikely. Not verified against the vendored ImGui: only its headers are in the build tree. | Store the slider value only when it is finite. |

**Pre-existing, outside the diff, not counted in the verdict:** unloading the mod races the game thread. The render
thread is safe: `ModLoader::UnloadMod` takes the unique lock (`ModLoader.cpp:334`), and `OnDraw3D`/`OnDrawUI` run
under the shared lock (`ModSDK.cpp:1095`, `1086`). But `ModSelector::ApplySelectedMods` (`UI/ModSelector.cpp:119-127`)
unloads from the UI side and deletes `AimAssist` while `OnFrameUpdate` may be running on the game thread. The
destructor's `UnregisterFrameUpdate` is a game call, and whether it waits for an in-flight callback is unknown. Every
SDK mod that registers a frame update has this. The ESP widens it because the callback now does real reads every
frame, even with the probe window closed. Test note: don't unload or reload AimAssist from the mod menu mid-mission.

## What I checked

### 1. Crash safety

Game thread (`CollectEspTargets`, `AimAssist.cpp:227-262`):
- `GetLocalPlayer` null-checks the player registry. `TEntityRef::operator bool` checks both the entity and the
  interface (`ZEntity.h:606-608`). `QueryInterface` returns null for a null entity, type registry or type
  (`ZEntity.h:378-381`). The player position is finite-checked.
- `GetCurrentCamera` is null-checked. `Globals::ActorManager` is null-checked.
- `m_activatedActors` is a `TMaxArray` with inline storage (`TArray.h:439-511`), so there is no array pointer that
  could be null. `m_nSize` is `uint32_t`, read once (line 236). Above the constexpr capacity (500) the frame is empty,
  as the spec asks. The loop stops at the count or at 100. The write index is always below 100.
- Per entry: a null `ZActor*` or null spatial entity is skipped (`FindActorSpatial`, 134-140), and so is a non-finite
  position. `IsAlive` is only reached with a non-null `ZActor*`.
- Zero actors, no player, no camera: empty frame with a fresh time, so nothing is drawn. Scene unload: no pointer
  survives the call.

Render thread (`DrawEspBoxes` and `DrawEspBox`, 556-605 and 754-780):
- Only values cross from the game thread. `m_Count` is at most 100 by construction.
- `RenderManager` and `m_pDevice` are checked (502-503). That is redundant but harmless: the SDK dereferences the same
  pointers unguarded at `DirectXTKRenderer.cpp:105` before any mod is called.
- NaN: a singular or garbage view makes `WorldToScreen` return true with NaN pixels, because `NaN <= 1e-6` is false.
  The SDK frustum test also treats NaN as *inside* (`ViewFrustum.cpp:131`, `NaN > eps` is false). What actually stops
  NaN is `!(h >= 2)` (577) and the ppm check (544-545). Both are written NaN-safe, so this holds.
- Division: only in `ToWorld`, guarded by |ppm| > 1e-3. In practice h >= 2 px keeps ppm far above that.
- `DrawLine3D` goes into `CustomPrimitiveBatch`. `Begin` was called before `OnDraw3D` (`DirectXTKRenderer.cpp:266-270`),
  and the batch wraps itself when full. 400 lines can't throw.

### 2. Threading

- `m_EspFrame` is written under `m_EspMutex` after collection (655-656) and copied under it before drawing (762-766).
  No game call and no draw call happens with the lock held.
- `m_EspColor` is only touched under the mutex, in two separate scopes (703-711). No nesting, so no double lock.
- Lock order: on the render thread, ModLoader shared lock, then `m_EspMutex`. The game thread takes only
  `m_EspMutex`. No cycle.
- Each atomic is read once per call: `m_EspEnabled` (630, 755, 679), `m_EspMaxDistance` (653, 692). No frame sees two
  different values.
- `OnDrawUI` and `OnDraw3D` both run from the Present hook on the render thread. `WorldToScreen`'s matrices are
  written and read on that thread only.
- Unload: see the pre-existing note above.

### 3. Read-only

No writes to game memory in the diff. On the game thread the game is called only through `GetCurrentCamera` and the
`IsAlive` vfunc. Everything else is SDK-side reads: the player registry, the type-registry hash lookup inside
`QueryInterface` (`ZString(std::string_view)` doesn't allocate, `ZString.h:28-31`), and `m_mTransform`. No
`GetObjectToWorldMatrix` and no `ZString` copies. On the render thread it reads `m_Constants`; drawing writes only to
SDK-owned buffers. No hooks, no registrations beyond the probe's existing frame update. Whether `IsAlive` itself
writes anything inside the game is game code and not checked (see Not checked).

### 4. Math

Derivation, checked against the code:
- `m_View` is the inverse of the matrix with rows (R, U, -F, P) (`DirectXTKRenderer.cpp:110-115`), with row vectors.
  A direction aR + bU times that inverse is exactly (a, b, 0). That holds even if R, U and F aren't orthonormal,
  because R and U are rows of the matrix being inverted.
- So foot + aR + bU has view coordinates v_foot + (a, b, 0): constant view z.
- In a perspective projection, clip w depends only on view z, so w is constant on the plane. Clip x is
  vx·P00 + vz·P20 + P30 and clip y is vy·P11 + vz·P21 + P31 (the cross terms P10 and P01 are 0). So pixel x is affine
  in a alone, and pixel y in b alone.
- Jitter and the pinhole offset sit in P20/P21, so they cancel in the deltas.
- `ppm_up` is measured, not assumed. It comes out negative because pixel y points down, so the top edge gets a
  positive b. The sign is handled.
- The lines are rasterised with the same `m_View`/`m_Projection` (`DirectXTKRenderer.cpp:133-134`) and the same
  viewport mapping as `WorldToScreen` (989-990). The corners therefore land where `WorldToScreen` says.

Numeric check (my own, independent of Agent 1's script). It ran in float32 like the C++, with the SDK's view
construction, a reversed-Z projection (infinite and finite far plane) with random jitter, and the SDK's plane
extraction and normalisation. 4,000 random NPC/camera cases per row:
- Self-consistent constants: worst corner error 0.027 px. With the camera 5 km from the origin: 0.36 px. Width/height
  equals 0.45 to within 3e-8.
- Roll ±34°, pitch down to -80°, and non-orthonormal axes all give the same result.
- Constants re-read after a 3° or 10° yaw: 13.5 px and 45 px (F2). A full 2x2 Jacobian only halves that, which is
  why the fix in F2 is a re-projection guard rather than better math.
- A hypothetical projection skew P01 = 0.05 gives 3.7 px. I don't expect skew in a perspective projection.

Edge cases:
- Small ppm: at 200 m, 40° vertical FOV and 1080 px height, ppm is about 7.4 px/m and h about 13 px. The 2 px floor
  is only hit beyond about 1 km.
- Huge ppm (NPC within a couple of metres of the camera): the head or foot leaves the screen, so the box is skipped,
  per spec.
- Steep downward view: h shrinks, and h < 2 px skips the box. This is the spec's 2D box definition and is accepted.
- Near and far planes: every corner shares the foot's depth, and the foot passed the frustum test, so lines aren't
  clipped. If F2 ever happens, the depth error is centimetres. That is still inside.

### 5. Frustum and `WorldToScreen`

- `WorldToScreen` fails only when w <= 1e-6, i.e. behind the camera (`DirectXTKRenderer.cpp:981`). Off-screen
  points return true with out-of-range pixels.
- `IsPointInsideViewFrustum` tests all six planes built from the same view x `cameraViewToClip`
  (`DirectXTKRenderer.cpp:124-127`, `ViewFrustum.cpp:35-41`). With an infinite reversed-Z projection one plane
  degenerates to zero and always passes, which is correct.
- Caveat 1: this is the same matrix only while distance culling is off. With it on, the planes use the game camera's
  FOV and a 50 m far plane (`ViewFrustum.cpp:16-31`). Off is the default, and `ModSDK::OnDraw3D` restores the flag
  after each mod (`ModSDK.cpp:1104-1106`), so other mods can't leave it on for us.
- Caveat 2: if `GetCurrentCamera` returns null on the render thread, the planes keep last frame's values
  (`ViewFrustum.cpp:10-14`). That is momentary at worst.
- Skipping unless foot, head and all four corners are inside equals "no partial boxes". The corners are at the foot's
  depth, so the side planes coincide with the screen edges. The plane epsilon (1/4096 m) is sub-pixel.
- `Draw()` binds no depth buffer (`DirectXTKRenderer.cpp:264`), so the lines are never hidden behind geometry.
- `DrawLine3D`'s own culling only drops a line when both ends are outside (1032-1035), so it never fires here.

### 6. Spec conformance

| Spec item | Result |
|---|---|
| Default off | OK (`AimAssist.h:76`) |
| Slider 10 to 200 m, default 60, typed values clamped | OK (`AimAssist.h:77`, cpp 694-699, `AlwaysClamp`); F5 is hardening only |
| Colour default red (1, 0, 0, 1) | OK (`AimAssist.h:80`) |
| Dead skipped | Via `IsAlive` (256); dead case unverified in game |
| Distance check before `IsAlive`, squared | OK: `\|\|` short-circuits on the squared test first (256) |
| Hard cap of 100 boxes drawn | Deviation: caps candidates, not drawn boxes (F1) |
| One pass, no per-frame allocation or sort | OK for the ESP path |
| No cross-frame game pointers | OK: `EspFrame` holds values only |
| Foot = position, head = +1.8 m on Z, w = 0.45 h, centred on mean x | OK (559, 581-591) |
| Skip if h < 2 px or h > 3x screen height | OK: 577; the 3x case can't happen with both points on screen |
| Units and up axis stated in a comment and the report | OK (552-555, report section 3) |
| Menu, loading, paused: nothing drawn | OK after 200 ms (F3) |
| Edge-case table rows | All handled (section 1 above) |
| Probe window unchanged | OK |
| Only `Mods/AimAssist/**`, no dependencies, no network | OK (only `<array>` added) |

Deviations Agent 1 listed:
- Distance measured from 47, not the camera: acceptable. The spec doesn't say which, and from the player is what a
  user expects.
- 200 ms staleness instead of 500 ms: acceptable. It is stricter. Only a game hitch over 200 ms blanks the boxes
  briefly, and the tail is F3.
- F11 hides the boxes: the user's decision, recorded in the spec, and it matches `ModSDK::OnPresent`
  (`ModSDK.cpp:1323-1328`).

### 7. Unverified assumptions

- `IsAlive` (vtable slot 11, `ZActor.h:40-42`) on a corpse. The call itself can't crash any more than on a living
  actor: same object type, same vtable. If the actor were freed, the spatial read before it would fail first. A
  wrong slot or a wrong value shows up in the test either way: all boxes missing (step 1) or the corpse keeps its box
  (step 5). Watch F4 when reading N.
- 200 ms staleness: fine at any normal frame rate. Boxes blink only below about 5 fps.
- `eUpdatePlayMode` stopping in menus: the probe's test 8 passed with the same assumption. F3 covers the tail.

### 8. Probe regression

Each hook calls the ESP part first, as a separate member function with its own early returns (630-632, 724-726, 784).
Nothing in the ESP path returns from the hook or throws, so the probe code after it always runs. ImGui
Begin/End and PushFont/PopFont are balanced in `DrawEspWindow`.

### 9. Scope and hygiene

There are 5 commits (`1636afe6`, `29b78247`, `8a55e67e`, `516e295b`, `92dfec4a`). All are signed (`G`), have
human-toned messages and no trailers, and touch only `Mods/AimAssist/Src/*`. None is pushed: no remote-tracking branch
contains `92dfec4a`, and `origin` is upstream. The working tree is clean.

## Claims checked (Agent 1's report)

| Claim | Result |
|---|---|
| Game/render thread split, no game pointer leaves the game-thread call | Confirmed |
| ImGui draw lists hide with F11 and fade to 30% with the panel closed | Confirmed (`ModSDK.cpp:1323-1328`, `ImGuiRenderer.cpp:906-911`) |
| `ModSDK::OnPresent` runs `OnDraw3D` only while the UI is visible | Confirmed (`ModSDK.cpp:1323-1328`) |
| `OnDraw3D` + `DrawLine3D` at full opacity | Confirmed; also not depth-tested (`DirectXTKRenderer.cpp:264`) |
| Distance from the player, order: entry, spatial, finite, squared distance, `IsAlive` | Confirmed |
| Stops after 100 matches in array order | Confirmed; that's F1 |
| 200 ms staleness | Confirmed; tail is F3 |
| Window controls and defaults, ESP runs with its window closed, settings not saved | Confirmed |
| Counts N and M, two atomics, no allocation | Confirmed; N is capped at 100 (F4) |
| 3.1 view matrix built from rows (right, up, -fwd, pos) at `DirectXTKRenderer.cpp:104-121` | Confirmed (105-121) |
| 3.2 plane has constant view depth, projection on it is affine | Confirmed; true even for non-orthonormal axes, as long as the axes match the matrix (F2) |
| 3.3 per-corner inversion | Confirmed |
| 3.4 lines on the plane project to straight pixel lines | Confirmed, but stronger than needed: any 3D segment in front of the camera projects straight. The plane is needed for the inversion and the depth guarantee, not for straightness. |
| 3.5 numeric check, corners within 3e-11 px | That figure is float64. The float32 C++ gets 0.03 px (0.36 px 5 km from the origin). Conclusion holds. |
| Inputs checked: finite foot, finite axes, \|ppm\| > 1e-3, NaN-safe comparisons | Confirmed. The NaN safety comes from the h/ppm checks, not the frustum test |
| Corners share the foot's depth, never cut by near/far | Confirmed |
| `WorldToScreen` fails only behind the camera | Confirmed (`DirectXTKRenderer.cpp:981`) |
| Frustum skip of foot, head and corners; h <= screen height covers the 3x rule | Confirmed |
| `IsPointInsideViewFrustum` uses the same matrices | Confirmed while distance culling is off (default, restored per mod); stale planes if the render thread has no camera |
| Self-check: null checks on both threads | Confirmed |
| Self-check: loop bounds, `m_nSize` read once | Confirmed |
| Self-check: no pointers across frames, no per-frame allocation | Confirmed for the ESP path |
| Self-check: files in scope | Confirmed |
| Self-check: no game-memory writes, only `GetCurrentCamera` and `IsAlive` called | Confirmed from source; `IsAlive`'s internals not checked |
| Self-check: online | Confirmed: nothing network-related |
| `m_Constants.cameraRight/Up` valid | Confirmed indirectly: the probe's markers were correct, and `m_View` is built from these fields, so they hold real data on this setup. Whether they stay unchanged between the two reads is F2. |

## Not checked

- What `IsAlive` does inside the game (side effects, or the right slot on 3.300.1.0). Game code. It needs a
  disassembly or the in-game corpse test.
- Whether the game writes `m_Constants` from another thread while Present runs (F2). Game code. The in-game fast-pan
  check below exposes it.
- Whether `UnregisterFrameUpdate` waits for an in-flight frame update (the pre-existing unload note). Game code.
- DLSS Frame Generation, or any Streamline present path that calls Present from another thread or for generated
  frames. Not in the SDK source. `m_Constants` is Streamline's `slConstants` (`ZRender.h:271-295`).
- ImGui's float text parsing in the vendored build (F5). Only headers are in `_build`.
- That the game's `cameraViewToClip` has no P01/P10 skew. It's standard for perspective, but it wasn't dumped.
- Nothing was built or run. No in-game check.

## In-game test steps (report section 8): would a failure be visible or silent?

1. Boxes appear: **visible** (boxes or none, plus N/M). An F2 skew would look plausible and only show during camera
   motion.
2. Distance slider: **visible** (boxes and N change). Remember the distance is from 47, not the camera.
3. Colour: **visible**.
4. Insert, then F11 twice: **visible**.
5. Kill, then pacify: the box vanishing is **visible**. The "N drops by one" check is **silent** if N is pinned at 100
   (F4): lower the slider until N < 100 first. Pacified is informational.
6. Turn away: stray or partial boxes are **visible**. NPCs left out by the cap (F1) are **silent**, because a missing
   box looks like "out of range". This only happens with more than 100 alive NPCs in range.
7. Frame rate: **visible** only for a big drop. A small cost is silent. The expected cost is small: per box, 4
   projections, 6 frustum tests (plus one inside each `DrawLine3D`) and 4 lines.
8. Menu, then another mission: a crash is **visible**. The up-to-200 ms tail of boxes on the loading screen (F3) is
   easy to miss. One clean pass doesn't prove the load and unload path safe.

Extra checks worth adding:
- With boxes on, pan the camera fast left and right. Boxes should stay rectangles that hug the NPCs. If they shear or
  lag in shape during the pan and snap back when still, that is F2.
- In a crowded spot, set the slider to 200 m. If N reads 100 and NPCs in view have no box, that is F1.
- Don't unload or reload AimAssist from the mod menu mid-mission (pre-existing race).
