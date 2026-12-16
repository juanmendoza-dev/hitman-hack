# Actor and camera probe: implementation report (Agent 1)

Date: 2026-12-15. Spec: `docs/specs/actor-camera-probe.md`. SDK clone branch: `probe` (local only, never pushed).

## 1. Built / not built

**Built.** Branch `probe` at `2561117d`, preset `x64-Release` (RelWithDebInfo), 2026-12-16.

- Command (Git Bash), from any folder:
  `PATH="$HOME/.cargo/bin:$PATH" RUSTUP_TOOLCHAIN=nightly cmd //c "C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\build-aim.bat"`
- Result: `BUILD OK`, exit 0. All 139 ninja steps, every target including `AimAssist`.
- Warnings: none from `AimAssist.cpp`. The whole log has zero `warning C` lines. The only warnings are Rust ones
  (`binrw` future-incompat note) and a CMake note about Corrosion, neither from our code.
- DLL: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\_build\x64-Release\Mods\AimAssist\AimAssist.dll`
  (exports `GetPluginInterface`, `CompiledSdkVersion`, `CompiledSdkAbiVersion`; imports only `ZHMModSDK.dll` and
  `kernel32.dll`, checked with `dumpbin`).
- `GAME_INSTALL_PATH` is empty in `CMakeCache.txt`, so `cmake --install` could not write into the game folder.
  I did not run any install.
- After the full build at `17418ea7` I fixed one bug (`2561117d`, see "Markers" below) and rebuilt incrementally:
  `BUILD OK`, no warnings.
- The Rust header step runs `cargo test` inside the source tree and leaves `ZHMModSDK/Rust/target/` and
  `ZHMModSDK/Rust/zhmmodsdk_rs.h` behind. Both are git-ignored upstream. No tracked file changed
  (`git status` on `probe` is clean).

Getting there needed a build prerequisite the project notes didn't list:

- The SDK compiles a Rust helper crate (`ZHMModSDK/Rust`, via Corrosion) and needs Rust **nightly**. With the
  user's OK I installed rustup (`winget install Rustlang.Rustup`) and `rustup toolchain install nightly --profile
  minimal`. Default toolchain is stable; nightly is installed alongside.
- The first configure ran before Rust existed and cached the stable `cargo`. I cleared it once with
  `cmake --preset x64-Release -U "Rust_*"` (after `vcvars64`).
- The header step (`ZHMModSDK_RustHeaders`) runs plain `cargo`, which follows rustup's default (stable), so the
  build needs `RUSTUP_TOOLCHAIN=nightly` in the environment. Without it, `build-aim.bat` fails with
  `E0554: #![feature] may not be used on the stable release channel`. I did not edit `build-aim.bat` (outside my
  allowed files). Options for later: add `set RUSTUP_TOOLCHAIN=nightly` to `build-aim.bat`, or run
  `rustup override set nightly` in the SDK clone folder.

## 2. What I changed

Commit range for Agent 2: `a3e3621f..2561117d` on branch `probe` in
`C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`.

- `Mods/AimAssist/Src/AimAssist.h`: snapshot structs (plain values only) and the plugin class.
- `Mods/AimAssist/Src/AimAssist.cpp`: the whole probe. Game-thread collection, window, markers, log dump.
- `CMakeLists.txt` (root): one line, `AimAssist` added to `MODS`.
- `Mods/AimAssist/CMakeLists.txt`, `build-aim.bat`: unchanged from the cherry-picked stub commit (`0f446880`, now
  `dc196fff` on `probe`).

`probe` was made from `a3e3621f` and `0f446880` was cherry-picked onto it. `aimassist` is untouched.

### Design, and where it differs from the spec's wording

- **Threads.** `OnDrawUI` and `OnDraw3D` run on the render thread. The game changes actors and scenes on the game
  thread. So every game pointer is read in a frame-update callback on the game thread
  (`RegisterFrameUpdate`, `eUpdatePlayMode`, the same mechanism Noclip and DebugMod use). That callback copies plain
  values (floats, `std::string`) into a snapshot behind a mutex. The render thread only copies the snapshot and draws
  it. No game pointer crosses threads or frames. The callback does nothing while the probe window is closed.
- **Stale data.** `eUpdatePlayMode` stops in menus, loading and pause. A snapshot older than 0.5 s is treated as
  empty: the window shows "no player", "no camera", "none", and no markers are drawn.
- **No hidden writes.** Three places in the SDK's usual code paths write game memory, and the probe avoids each:
  - Transforms are read straight from `ZSpatialEntity::m_mTransform`, not through `GetObjectToWorldMatrix()`, which
    calls the game's cache refresh (`ZSpatialEntity_UpdateCachedWorldMat`) when a dirty bit is set. Cost: a position
    can lag one game update.
  - `m_sActorName` is read by `const&` and copied as bytes (max 128). Copying a `ZString` bumps the game's
    refcount. `ZActor::GetActorName()` is not used (it returns a `ZString` by value and does a resource lookup).
    Bytes outside printable ASCII become `?` (see "Markers").
  - Marker text goes to `DrawText2D` as a non-owning `ZString(std::string_view)`. A string literal would pick the
    allocating `ZString` constructor, which uses the game's allocator.
  - The only write is the one frame-update registration, the SDK's normal mod mechanism.
- **Actor spatial entity.** Taken from the array entry's own `m_entityRef`, not from `s_Actor->GetID()`. That avoids
  one unverified virtual call (`GetID` sits next to `Activate`/`Deactivate` in the vtable).
- **Loop bound.** `min(m_activatedActors.m_nSize, 500)`. `NextActorId` is only displayed, never used as a bound.
  Every entry, interface pointer and query result is null-checked. Entries with a non-finite position are skipped
  (and counted) so the distance sort never sees NaN.
- **FOV.** Not from `ICameraEntity::GetFovYDeg()`: that is a virtual call through an unverified slot that no default
  SDK path calls (`ViewFrustum` only calls it when distance culling is on, which defaults to off). The user chose the
  alternative: `fovY = 2·atan(1/m22)` of `RenderManager->m_pDevice->m_Constants.cameraViewToClip`, the matrix
  `WorldToScreen` already projects with every frame. It is read on the render thread, where the SDK reads it.
- **Markers.** Drawn in `OnDraw3D` with `IRenderer::DrawText2D` (a "+" glyph plus the name), not with ImGui.
  `WorldToScreen` returns swapchain pixels and `DrawText2D` draws in the same space. ImGui uses the window's client
  rect, which can differ. Green = alive, red = dead. A yellow "o" marks the point 10 m along the camera forward
  vector, which should sit at the screen centre.
  - `DrawText2D` is called by no existing mod and not by the SDK itself. I checked its setup: `m_Font`,
    `m_SpriteBatch` and `m_ResourceDescriptors` are created unconditionally in `SetupRenderer`
    (`DirectXTKRenderer.cpp:807-820`), and `OnDraw3D` only runs after setup succeeds.
  - I parsed the embedded font (`Fonts/RobotoRegularSpritefont.cpp`): 95 glyphs, exactly 0x20 to 0x7E, no default
    character. DirectXTK throws on a character it has no glyph for, and that would crash the render thread. The
    first build passed bytes ≥ 0x80 through to marker text, so a garbage name (wrong offset) or an accented one
    could crash the game. Fixed in `2561117d`: `ReadActorName` keeps 0x20 to 0x7E and turns everything else into
    `?`. Side effect: accented letters show as `?` in the window and log too.
- **No camera.** The actor table still lists up to 15 valid actors, in array order, with distance and screen shown
  as "-". No markers are drawn.
- **Extra diagnostics** (cheap, read-only): raw `|ZAxis|` and the 3x3 determinant of the camera matrix, the
  projected forward point next to the window centre, and the actor counts (array size, `NextActorId`, valid, skipped).

## 3. Conventions and math

Stated in the comment block at the top of `ReadCamera` in `AimAssist.cpp`, with file and line references.

- Units: metres. World Z is up (DebugMod puts head labels at the top of an actor's bounds on z).
- `m_mTransform` stores the object's local axes in world space as rows (`XAxis`, `YAxis`, `ZAxis`, `Trans`), used
  with row vectors.
- Camera: X = right, Y = up, Z = backward. Forward = -Z, up = +Y. Right-handed.
- Inputs assumed valid: a finite matrix with a non-zero Z axis. If any component is not finite, or |Z| < 1e-6, the
  camera is reported invalid for that update ("camera matrix is not finite" / "camera Z axis has zero length"):
  no forward vector, no distances, no markers, no division.

Derivation:

1. `ZMath.h:665-669` names the camera rows `CameraRight`, `CameraUp`, `CameraBackward`; `DirectXTKRenderer.cpp:110-115` builds the render camera's world matrix from rows (right, up, -cameraFwd, pos).
2. So forward = -ZAxis / |ZAxis| (Noclip.cpp:109 also moves forward along -ZAxis).
3. right × up = backward, so the basis is right-handed; the probe shows det = (X × Y) · Z, which should be about +1.
4. distance = |actor.Trans − camera.Trans| in metres; nearest 15 by `partial_sort` on that.
5. fovY = 2·atan(1 / P[1][1]) in degrees, since P[1][1] = cot(fovY / 2) for a perspective projection (`ViewFrustum.cpp:30` builds the same kind with `MatrixPerspectiveFovRH`).

## 4. Assumptions still unverified

None of these is proven. The SDK headers' `static_assert`s prove nothing about the game. "Git history" is what
`git log -S` / `git show` on the headers at `a3e3621f` shows; it is context, not proof.

| Field or slot | What I read | How the in-game test exposes a wrong value |
|---|---|---|
| `Globals::ActorManager`, `ZActorManager::m_activatedActors` at 0x1F68, its `m_nSize` (0x1F68 + 500×16 = 0x3EA8) | Pattern global resolves (scan). Offset added in `c2e1cc3d` (2025-12-08). Maintainer fixed later `ZActorManager` offsets in `04e53a1e` (2026-11-16) and left 0x1F68 as is. | "size" in the window is 0 with NPCs around, far above the visible count, or 500. "skipped" is large. Worst case a crash when the window opens. |
| `Globals::NextActorId` | Pattern global. Displayed only. | Shown next to size. A wild value there doesn't affect anything else. |
| Array entry layout `TEntityRef<ZActor>` = {`ZEntityRef`, `ZActor*`} | Header template; the entity ref is used for `QueryInterface<ZSpatialEntity>`. | "skipped" equals "size", or a crash. |
| `ZActor::m_sActorName` at 0x498 (`ZString` {length+flags, `char*`}) | Last moved in `532bce77` (2026-08-27, "for game version 3.280.0.0"). `cc5760c8` (3.290.1.0) only changed tail padding. | Garbage, `?`-filled or `<empty>` names, or a crash when the window opens near NPCs. |
| `IActor::IsAlive` (slot 11) and the `IActor` base offset inside `ZActor` | Slot order unchanged since `7b9c0d6f` (2021-05-19). The base offset depends on the whole `ZActor` base-class list, which changed in `532bce77`. No built mod calls `IsAlive` (only `Hitmen`, which is commented out of `MODS`). | A killed NPC stays "alive", or everyone reads "dead". If the base offset is wrong this calls some other function: possible crash or odd behaviour. **This is the riskiest call in the probe.** |
| `ZSpatialEntity::m_mTransform` at 0x20 (`SMatrix43`) | Unchanged since 2021/2022 (`658909b4`, `9ac5dfd7`, `046fc8ba`). `4b3f9536` (2026-08-12) added vtable slots only. | Positions that don't move when NPCs walk, are all the same, or are absurd (> 10,000 m). Non-finite ones show up as "skipped". |
| Raw `m_mTransform` instead of `GetObjectToWorldMatrix()` | Cache may be one update old. | At most a one-frame lag. If positions freeze while NPCs move, suspect the offset first, then the cache. |
| `Functions::GetCurrentCamera` + forward = −ZAxis | Pattern resolves (scan). Convention per section 3. | Yellow "o" not at the screen centre; "Point 10 m ahead projects to" far from "window centre"; det about −1 (mirrored); raw \|Z\| far from 1 (wrong matrix). |
| `RenderManager->m_pDevice` (0x14180) `->m_Constants` (0x400) `.cameraViewToClip.m22` | Same data `WorldToScreen` uses every frame. | FOV far outside about 30 to 100 degrees. If these were wrong, the SDK's own 3D drawing would be off too. |
| `WorldToScreen` / `DrawText2D` | SDK renderer, swapchain pixels. `DrawText2D` is used by no existing mod; setup and glyph set checked (section 2, "Markers"). | Markers off the NPCs while positions look plausible. Markers tiny or huge (font scale unknown). |
| `eUpdatePlayMode` stops in menus and loading | Assumption from the enum (`eUpdatePaused` is separate). | If it keeps ticking during loading, the window shows "live" there. Still safe: reads stay on the game thread. |
| `SDK()->GetLocalPlayer()` | SDK internals (`PlayerRegistry`). | "no player" in a mission, or a player position that doesn't follow 47. |

## 5. Untested

- Nothing has run in the game. No agent launched or injected anything. "Built" only means it compiles and links.
- Every offset and slot in section 4.
- The camera convention (forward = −ZAxis, right-handed) in the running game.
- Whether `eUpdatePlayMode` really stops during loading, menus and pause.
- `DrawText2D` marker size and look (no existing mod uses it).
- Behaviour when the game window and swapchain sizes differ (e.g. DPI scaling).
- Mod unload/reload from the SDK mod selector while the window is open.
- There are no unit tests; the SDK has none for mods and the code is all game-memory access.
- The SDK's own first-run behaviour with this build (crash-reporting dialog, update check), beyond reading its source.

## 6. Install steps for the user

**Done 2026-12-16 by Agent 1, at the user's explicit request.** Steps 2 to 4 below were carried out from the
`2561117d` build: the game wasn't running and none of the files existed beforehand. Each copied DLL is
byte-identical (`cmp`) to the build output, and `mods.ini` has exactly the content in step 4. To update after a
rebuild, close the game and copy the new `AimAssist.dll` (and the SDK DLLs if the SDK changed) over the old ones.

Written for the user to do; no agent touches the game folder unless the user asks. The README's install is "extract the release zip into `Retail`";
that zip is the build's install tree. Below is the minimal set from this build, so the SDK and the mod come from the
same commit (the loader marks a mod built against a different SDK ABI version as incompatible, `ModLoader.cpp:92`). No SDK is installed in the game
folder today (checked read-only), so there is nothing to replace.

Build folder `B` = `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\_build\x64-Release`
Game folder `R` = `C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail`

1. Close the game.
2. Copy into `R`:
   - `B\DirectInputProxy\dinput8.dll` (the loader)
   - `B\ZHMModSDK\ZHMModSDK.dll`
   - `B\ResourceLib_HM3.dll` (`ZHMModSDK.dll` needs it at load, checked with `dumpbin /dependents`)
3. Make the folder `R\mods` and copy `B\Mods\AimAssist\AimAssist.dll` into it. Don't copy the other sample mods:
   some of them (OnlineTools, DiscordRichPresence) talk to online services.
4. Create `R\mods.ini` with:
   ```ini
   [sdk]
   console_key = 0x52
   crash_reporting = false
   disable_update_check = true

   [AimAssist]
   ```
   `console_key = 0x52` makes Insert open the SDK panel instead of `~` (user's choice). The SDK compares only the
   8-bit scan code (`ImGuiRenderer.cpp:1293`), so Numpad 0 with NumLock off (same code, no extended flag) also opens it.
   `crash_reporting = false` skips the first-run dialog and stops crash reports being sent to the SDK developers
   (that would need `crashpad_handler.exe`, which is left out on purpose). `disable_update_check = true` stops the
   SDK asking `api.github.com` for a newer SDK at start. `[AimAssist]` enables the mod (one section per enabled mod).
5. Start the game offline (for example with the network disconnected) and continue offline when the game offers it.
   Open the SDK panel with Insert and click "AIM ASSIST PROBE".

To uninstall (README): delete `R\dinput8.dll`. To remove everything, also delete `ZHMModSDK.dll`,
`ResourceLib_HM3.dll`, the `mods` folder, `mods.ini` from `R`, and `ZHMModLoader.log` from the `HITMAN 3` folder (one level above `R`).

## 7. In-game test script

Offline, a Hitman 1 mission (Paris or Sapienza). The spec's list, with what I learned added in *italics*.

1. Start the game offline, load a mission, open the SDK menu, enable the AimAssist probe window.
   *Open the SDK panel with Insert; F11 shows or hides the SDK UI. Click "AIM ASSIST PROBE". Close the
   SDK panel: the window stays on screen while you play. The first line should read "Status: live".*
2. Walk around: player and camera position change. Camera is near the player (a few metres, third-person).
3. Turn the camera: forward vector changes, stays unit length (about 1.0), points where you look.
   *The shown forward is normalised, so check "raw |Z|" instead: it should stay about 1.000. "det" should stay
   about +1.000. The yellow "o" sitting at the screen centre is the check that counts. "Point 10 m ahead projects
   to" should be close to "window centre", but those two numbers use different pixel spaces (render size versus
   window size), so a constant scale difference between them is not a camera failure. Look up: forward z goes
   positive. Look down: negative. The FOV line should show a plausible
   vertical FOV (roughly 40 to 80 degrees).*
4. Look at NPCs: markers sit on them. Names are readable words. Nearest-first order matches reality.
   *Accented letters show as `?` (the marker font has only plain ASCII). A name that is mostly `?` means garbage.*
   *The "+" marks the actor's origin, normally at the feet, not the head. Green = alive, red = dead. In the Actors
   line, "size" should be in the same range as the number of NPCs loaded nearby, and "skipped" should normally be 0.*
5. Walk toward one: its distance falls smoothly in metres.
6. Pacify or kill one (offline, in-game as normal): its row flips to dead.
   *Use a kill for this check. The game has separate `IsDead`, `IsAlive` and `IsPacified` functions, so a pacified
   (knocked out) NPC is probably still "alive". That would not mean the slot is wrong.*
7. Go back to the main menu and into another mission: no crash, window shows "no player" in between.
   *During loading the window shows "Status: no game update for 0.5 s" with "no player" / "no camera" and an empty
   table. The SDK notes that a player can exist on the main menu, so the menu itself may show a player position or
   stay on "no game update". Pass = no crash, and no old actor rows or markers left after loading.*
8. Press the dump button once, paste the log lines back to Agent 0.
   *Open the SDK panel so the window takes mouse input, then click "Dump snapshot to log". The lines start with
   `[AimAssist]` and appear in the SDK console (Insert) and in `ZHMModLoader.log`, written to the game's working folder
   (found at `HITMAN 3\ZHMModLoader.log`, the game root, not `Retail`). The SDK truncates that file at every game
   start, so copy the lines before relaunching.*

Also check:

- Pause menu: "Status: no game update" and the markers disappear. Expected.
- If the game crashes, say when: when the window opened, near NPCs, on a kill, or during loading. Opening the window
  near NPCs first exercises `m_activatedActors`, `m_sActorName` and `IsAlive`.

Any failed check means that offset or convention is wrong. Report which one, using the table in section 4.

## 8. In-game test result (2026-12-16)

- **User reports all checks in section 7 passed**, offline, no crash. In the user's words: "everything does
  work. I see the NPCs being marked." Markers on the NPCs means the transform offset, the camera and the projection
  all agree (spec, "Markers").
- **Game version at test time was 3.300.1.0, not 3.300.0.0.** Steam updated `HITMAN3.exe` at 2026-12-16 00:19:21,
  one minute after the install and before the test. Now: size 41,930,632 bytes, SHA-256
  `2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F`, file version 3.300.1.0.
  `docs/version-check.md` still describes 3.300.0.0. So the probe's offsets passed on **3.300.1.0**, with an SDK
  built from `a3e3621f` (made for 3.300.0.0).
- **Step 8 (dump) was skipped:** the user confirmed the button wasn't pressed, so no numbers were logged.
  `HITMAN 3\ZHMModLoader.log` (the game root, not `Retail`) had only startup lines when read at 00:34. To get
  numbers later: load a mission, press Insert, click "Dump snapshot to log", and read the log before relaunching
  (the SDK wipes it at every launch).
- Other log lines, none affecting the probe:
  - `Could not locate address for function 'ZWorldInventory_DestroyItem'`: the 3.300.1.0 change the version
    check predicted. Only the Editor mod uses it (not installed). Upstream `d5aa0173` updates this pattern.
  - `Could not patch SetUnhandledExceptionFilter. Crash reporting will not work.` A `PatchCode` pattern, probably
    not covered by the version check's scan. Crash reporting is off anyway.
  - EOS (Epic Games build only) and "No SMF deployment found" (Simple Mod Framework not installed): expected.
- For Agent 0: record the probed offsets against 3.300.1.0, and decide whether to move the SDK base to `d5aa0173`
  and re-run `tools/verify_patterns.py`, as `docs/version-check.md` recommends after an update.

## 9. Dump result (2026-12-16, game 3.300.1.0, SDK built from `a3e3621f`)

Second dump, taken in a live mission, offline. Full log: `docs/probe-dump-3.300.1.0.log`. (The first dump was taken
on a menu/loading screen and showed "no player", so it proves nothing.)

Confirmed on 3.300.1.0 by logged numbers:
- `m_activatedActors` at 0x1F68: size 337, `NextActorId` 337, valid 337, skipped 0.
- `ZActor::m_sActorName` at 0x498: real names (non-ASCII letters show as `?`, that's the probe's ASCII filter).
- `IActor::IsAlive` call: returned "alive" for all listed actors. The dead case is **not** yet seen.
- `ZSpatialEntity::m_mTransform` at 0x20: plausible positions, distinct per actor, foot level.
- Camera: position and forward sane (raw |Z| 1.000, det 1.000). A point 10 m ahead projects to (1280, 540), the
  window centre (1280, 540). So the forward = -ZAxis convention and the projection are right.
- Axes: **Z is up.** Every actor and the player sit at Z about -1.53 (flat floor) while X and Y vary by tens of
  metres, and the camera Z is 0.21, 1.74 m above the player's feet Z. So the camera is at eye height over a
  foot-level player position. The head position is therefore roughly feet Z + 1.7 m for a standing NPC, to be
  replaced by a proper bone lookup in the aimbot research spec.
- `RenderManager` projection: vertical FOV 32.4 deg (first dump) and 40.0 deg (second). Both in range.

Still unconfirmed: `IsAlive` on a dead NPC; head position (no bone lookup in the SDK).
