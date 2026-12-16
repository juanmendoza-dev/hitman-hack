# Research: how can an internal mod turn the player's aim?

Date: 2026-12-16. Agent 1 (researcher), read-only. Prompt: `docs/handoff-prompts/agent-1-aim-apply-research.md`.
SDK clone `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`, branch `esp` (base `a3e3621f`). Every file:line below
is on `esp`. Everything cited also exists unchanged on `master` (`d5aa0173`): `git diff --stat a3e3621f master` touches
only `ZHMModSDK/Src/Functions.cpp` (the `ZWorldInventory_DestroyItem` pattern), so "on esp" means "on master" for every
row here. Nothing was built, run or edited.

## 1. Answer

**Probably yes, with one in-game check first.** The SDK already hooks the game function that hands look input to the
game, `ZInputAction::Analog` (`Hooks::ZInputAction_Analog`, `Hooks.h:173`). A detour on it can add a small value to the
mouse-look reading for the horizontal and vertical look actions. The game then turns its own camera, crosshair and aim
as if the mouse had moved, so view and shots stay together and nothing in game memory is written. The strongest
evidence is in SDK history: from October 2022 to August 2023 the SDK itself detoured this function and returned 0 for
`"eIAKBMLookHorizontal"` and `"eIAKBMLookVertical"` (and stick and `TurnCamera`/`TiltCamera` names) to stop the camera
turning while its menu was open (`e21cd642`, `bc8862ac`, commented out in `4b4a920b`, deleted in `afb1c7e6`). The hook
installs cleanly on 3.300.1.0 (no error in the user's loader log). What isn't known: whether those action names still
reach this function in the current game, how many look units make a degree, and how often per frame the game asks.
A short read-only check (section 5, part 1) answers the first, and a bounded nudge test (part 2) answers the rest.
Writing the camera transform directly is the wrong path: no SDK mod does it for the gameplay camera, and it would
probably be overwritten each frame and could leave the aim behind.

## 2. Candidates

"Verified" means seen working in our own in-game test on 3.300.1.0. Nothing in this table is verified yet. All rows
exist on both `esp` and `master`.

| # | Candidate | Source | What it writes | Verified? | Risks | Failure cases |
|---|---|---|---|---|---|---|
| A | **Detour `ZInputAction::Analog`, add a delta for the look actions** (type c, acting on the input values of type b) | Hook `Hooks.h:173`, pattern `Hooks.cpp:210-215` (same bytes as `Functions.cpp:76-81`). `ZInputAction` {`m_szName`, `m_pkMap`, `m_iSeq`} `ZInput.h:40-49`. Action ids `Enums.h:8870-8871` (`eIAKBMLookHorizontal/Vertical`), `:8860-8861` (right stick). Past SDK use: `git show e21cd642` (`ImGuiRenderer.cpp`, block list + `return 0.0`), `bc8862ac` (adds `TurnCamera`, `TiltCamera`), `4b4a920b` (commented out), `afb1c7e6` (deleted). Return type fixed to `float` in `77789338` (2026-08-14, in our base) | No memory. Changes the `float` the game's own code receives for one named action, for the frames we choose | No. Partial: the pattern resolves uniquely on 3.300.1.0 (`docs/version-check.md`), and every `PATTERN_HOOK` is installed when the SDK loads (`HookImpl.h:386-392`, `:613-618`), so this hook has been live, passing values through, in all of the user's sessions. The loader log shows no error for it. | Action names come from 2022 code (game 3.1x) and may have changed. Calls per frame unknown. Units unknown (mouse delta or stick rate). Thread unknown. Needs a hook detour, so Agent 2 review. | Names never seen (game reads look elsewhere now). Names seen but the camera doesn't move (value not used for the camera). Turns the wrong way, overshoots or wobbles (gain or sign). Moves 47 instead (wrong name). |
| B | **Write `SGameInput::m_fGameInput[72]`** via `ZHitman5::m_pCharacterInputProcessor` (0x810) → `m_pInput` (+0x18) | `ZHitman5.h:390-405`, `:470`. Only user: `Mods/Hitmen/Src/Hitmen.cpp:263`, `:321-325`, which copies 0x148 raw bytes from `m_pInput + 8` of one hitman into another's | Game-owned per-frame input floats of the player character | No. Offset set in `532bce77` (3.280.0.0), untouched by `cc5760c8` (3.290.1.0). No built mod reads it. Hitmen is a networked mod (`steamnetworkingsockets`, `Hitmen.cpp:26`, `:49`), commented out of the build (`CMakeLists.txt:59`), and its frame update is half commented out. Read here as evidence only: never build or enable it (ground rule 1). | No enum says which of the 72 floats is look X/Y. The game probably refills the array every frame (guess), and whether our frame update runs between the refill and the camera's read is unknown. A write through a two-pointer chain whose first offset no running code has checked. | Wrong index moves or triggers something else. Write lands before the refill: no effect. Write lands after the camera read: one-frame lag. Wrong offset: crash. |
| C | Write the render camera's transform: `GetCurrentCamera()` then `SetObjectToWorldMatrixFromEditor` (slot 31) or raw `m_mTransform` | `Functions.h:89`, `ZSpatialEntity.h:29`, `:59`, `ZCameraEntity.h:36-44` | The camera entity's world matrix | No | Every SDK mod that controls a camera uses the separate free camera instead: FreeCam (`FreeCam.cpp:240-257`) and Editor's track cam (`Editor/Src/Components/Actors.cpp:909-936`) switch the render destination to `m_pFreeCamera01` and (by default) switch 47's input off. None writes the gameplay camera. The hero camera system (`ZHM5MainCamera`, `ZHitman5.h:382`, `:504`, undeclared) most likely recomputes the camera every frame (guess). | Snaps back the next frame, or flickers. The view turns but the hero camera's own yaw/pitch, which the aim probably uses (guess), doesn't: shots go elsewhere. **Rejected.** |
| D | Rotate 47's body: player `ZSpatialEntity`, `SetObjectToWorldMatrixFromEditor` | Noclip writes the player matrix every frame (`Noclip.cpp:100-120`) but cripples movement first (`:123-153`) | 47's world matrix | No | A third-person orbit camera doesn't follow body yaw (guess). No pitch. Fights locomotion. | View doesn't turn. **Rejected.** |
| E | `ZHitman5::m_rMainCamera` (0x13A8) → `ZHM5MainCamera` | `ZHitman5.h:382`, `:504` | Nothing usable | n/a | Forward declaration only, no fields, no functions. Offset moved in `cc5760c8`. | Dead end without a disassembler and a running game. **Rejected.** |
| F | Free-camera helpers: `ZFreeCameraControlEditorStyleEntity_Rotate`, `ZCameraUtil_PanCamera` | `Functions.h:324-344`, used at `FreeCam.cpp:475-513` | The free camera only | Upstream, in FreeCam | Only work while freecam is the render source, and freecam turns 47's control off (`FreeCam.cpp:218-224`). | Can't aim 47's gun. **Rejected.** |
| G | Recoil: `ZHM5WeaponRecoilController::m_vRecoil` (`SVector2`), hook `ZHM5WeaponRecoilController_RecoilWeapon` | `ZHitman5.h:423-428`, `Hooks.cpp:664-669`, Player mod zeroes it after the original (`Player.cpp:676-693`) | A 2D kick | Upstream (no-recoil option) | Runs only when a shot fires. Units unknown. Recoil recovery probably pulls the view back (guess). | Not a steering channel. **Rejected.** |
| H | Render hook `ZRenderGraphNodeCamera_Traverse` | `Hooks.cpp:378-384`, used by Editor's asset preview | Render-side camera only | n/a | Changes what is drawn, not what 47 aims at. | View and aim disagree by design. **Rejected.** |
| I | Game's own aim assist | `ECameraAssistanceMode` (`eCAM_TrackAssist`, `eCAM_AutoTrackTarget`, `Enums.h:2961-2966`), `EAimAssistActivationState` (`Enums.h:2531`) | n/a | n/a | Enums only. No class, field or function in the SDK. | Needs reverse engineering. Not ranked. |

Not ranked, for later: silent aim. `Hooks::ZHM5ItemWeapon_FireProjectiles` exists (`Hooks.cpp:671-676`) and the Player
mod already wraps it (`Player.cpp:695-715`, sets `m_fPrecisionFactor` at `ZItem.h:278` after the original), but the SDK
has no projectile origin or direction field on `ZHM5ItemWeapon` (`ZItem.h:241`). Separate research when the user wants it.

### Risk detail for A and B (the two that could work)

| Question | A: Analog detour | B: `SGameInput` write |
|---|---|---|
| Offset, slot or pattern unverified on 3.300.1.0? | No offset or slot. The pattern resolves and the hook installs (loader log). Unverified: the action names, and whether the hero camera calls this function at all today. | `ZHitman5` + 0x810 and `ZCharacterInputProcessor` + 0x18 unverified. Look indices unknown. |
| Overwritten every frame? | Not applicable. We don't write state: we change the value the game reads, and the game keeps the turn in its own camera state, like a real mouse move. The delta must be supplied on every frame we want to turn. | Probably yes (guess): the input processor rebuilds it from devices each frame. |
| Thread and point in the frame | The detour runs on whatever thread calls `Analog` (unknown; FreeCam's own calls come from its game-thread frame update). Compute the delta in our game-thread frame update (`AimAssist.cpp:641-643`, priority 1, `eUpdatePlayMode`) from the raw camera matrix, publish it through atomics, and have the detour read only those atomics and `th->m_szName`. Expect one frame of latency. | Must land after the refill and before the camera reads it. Our frame update's place in that order is unknown. |
| Cutscene, menu, pause | Pause, menus, loading: `eUpdatePlayMode` stops, so the published delta must expire (zero it when older than about 50 ms). Cutscenes: the game presumably ignores look input, so the delta does nothing (guess). The detour must not keep pushing: stop when the error stops shrinking. | Same, plus writes into a struct that may be torn down during loading. |
| Disguise change, ladder, cover | The game decides whether look input applies and clamps it. If the camera can't turn, the error stays and the stall check stops us. Guess, covered by optional test steps. | Same questions, plus unknown side effects of writing other slots. |
| Camera vs real aim desync? | None added. The game turns its own camera and aim from the input (guess, the same path as a real mouse). Third-person parallax between camera ray and muzzle is the game's own behaviour. | Same if it works at all. |
| Hook or write? | Hook (detour on an existing SDK hook, no new pattern). It changes return values and writes no memory. Agent 2 review needed. | Plain write, no hook, but a write into game memory through unverified offsets. Agent 2 review needed. |

## 3. Recommendation

- **Primary: A, the `ZInputAction::Analog` detour.** It writes no game memory, needs no unverified offset, uses a hook the
  SDK installs anyway, and lets the game do the turning, so crosshair, camera and shots stay consistent. The SDK
  maintainer used exactly this mechanism, with these names, to freeze the camera (2022-2023). Risk is concentrated in
  one question that a read-only check answers: do the look action names still reach this function?
- **Fallback: B, the `SGameInput` array**, and only in two steps. First a read-only dump of the 72 floats while the
  user moves the mouse, to find the look slots and to check that `ZHitman5` + 0x810 holds a plausible pointer. Only if
  that works, a bounded write test. It's the fallback because A failing most likely means the game reads look input
  through a different layer, and `SGameInput` is the next layer the SDK exposes.
- **Rejected: C to H.** C is the tempting one, but no SDK mod writes the gameplay camera, and both known camera mods go
  out of their way to swap in a separate camera instead.

What would change this:

- **Part 1 (section 5) shows no look names, or part 2 shows the camera ignoring the delta:** drop A, go to B's
  read-only step. If B shows no look slot either, stop: the next step is reverse engineering the hero camera
  (`ZHM5MainCamera`) with a disassembler and a running game, which is the user's call.
- **The names show up under different strings** (for example only `TurnCamera`/`TiltCamera`): A still works with those
  names. Nothing else changes.
- **Input device:** the user aims with a mouse (answered 2026-12-16), so the targets are the mouse-look names. A
  controller would need the right-stick names instead, and stick input is a turn *rate* bounded to about ±1, which caps
  turn speed and adds to the player's own stick input.
- **The response depends on frame time:** the look value is a rate, not a per-frame delta. The closed loop in
  section 4 still works; the aimbot then specifies turn speed in degrees per second.
- **An SDK update that declares a hero camera API** (watch `ZHitman5.h`, `ZCameraEntity.h`, `Functions.h`).

## 4. Aim math inputs

Not the aimbot spec, just what it needs. Conventions as confirmed in-game (`docs/reviews/actor-camera-probe-impl.md`
sections 3 and 9): metres, world Z up, camera matrix rows right (X), up (Y), backward (Z), forward = -ZAxis,
right × up = backward. In the probe dump the camera sat about 4.1 m from 47 horizontally and 1.74 m above his feet, so
it orbits a pivot near 47: turning it also moves it.

- **Inputs, each frame, on the game thread:** camera matrix M (raw `m_mTransform` of `GetCurrentCamera()`, as the probe
  reads it), C = M.Trans, F = -M.ZAxis / |M.ZAxis|, R = M.XAxis / |M.XAxis|. Target P (head point from
  `docs/specs/head-position-research.md`). d = P - C.
- **Valid before use:** M and P finite, |M.ZAxis| > 1e-6, |d| > 0.5 m, camera roll small (|R.z| < 0.1), camera pitch
  within ±80 deg, snapshot fresh.
- **Angles (world, Z up):** camera yaw ψc = atan2(F.y, F.x), pitch θc = asin(clamp(F.z, -1, 1)).
  Target yaw ψt = atan2(d.y, d.x), pitch θt = asin(clamp(d.z / |d|, -1, 1)).
  Errors e_yaw = wrap(ψt - ψc) into (-180, 180] deg, e_pitch = θt - θc. Recompute every frame from the current C,
  because C moves as the camera orbits.
- **What A wants: a per-frame input value** for each look action, in the game's own units, not angles. Convert with a
  measured gain: g_yaw = Δψc / Σu_yaw over a short pulse of known input (same for pitch). The gain carries the sign, so
  no assumption about which way "positive mouse X" turns or whether the user inverted Y. Then
  u = clamp(k · e / g, -u_max, +u_max).
  - Derived but not relied on: with Z up and right = -Y when facing +X, turning right lowers ψ.
  - Gain differs per camera mode (normal, aiming, scope zoom) and with the user's sensitivity setting. Re-measure it
    online from the last few frames' response when |u| is large enough, or calibrate per mode.
  - The same delta goes to every call of that action name within the frame, which is what a real mouse looks like to
    every reader. The calibration measures the end-to-end gain under that rule, so the call count doesn't matter as
    long as it's stable.
- **What B wants:** the same u values, written into the look slots, if part 1 of B finds them.
- **What C would want (rejected, for completeness):** a full matrix with roll 0: F' = (cos θ cos ψ, cos θ sin ψ, sin θ),
  R' = normalise(F' × (0,0,1)), U' = R' × F', rows (R', U', -F', C).
- **Smoothing:** each frame remove a fraction k of the remaining error. Frame-rate independent: k = 1 - exp(-dt / τ).
  The UI's "0 = instant snap" means k = 1, but with one frame of latency and any smoothing the game applies, k near 1 can
  overshoot. Test with k about 0.3 and cap |u| per frame (u_max). A stops on its own when the error is below a
  threshold.

## 5. Verification plan

A small extension of the probe window, built on the `esp` branch by Agent 1 and reviewed by Agent 2 (hook plus changed
input values). One build, one session for the user. Off by default.

### Part 1: "Find look inputs" (read-only)

- One detour on `Hooks::ZInputAction_Analog`, added once at plugin init like FreeCam and Player do
  (`FreeCam.cpp:115`, `Player.cpp:30-36`), gated by an atomic flag. With the flag off it returns `Continue` at once.
  The SDK removes it on mod unload (`ModLoader.cpp:345`).
- With "Find look inputs" ticked: call the original, record, return the **same** value (`CallOriginal`, then
  `HookResult<float>(HookAction::Return(), value)`, the pattern `Player.cpp:676-693` uses). Recording: copy at most 47
  bytes of `th->m_szName`, printable ASCII only, into a fixed 64-slot table with a call count per frame and the largest
  |value| over the last second. No heap allocation per call. Null-check `th` and `m_szName`.
- Window: list of names with a non-zero value in the last second, their calls per frame and their peak value. Highlight
  the names from SDK history: `eIAKBMLookHorizontal`, `eIAKBMLookVertical`, `TurnCamera`, `TiltCamera`,
  `eIAStickRightHorizontal_Analog`, `eIAStickRightVertical_Analog`, `AnalogRightX`, `AnalogRightY`. A "Dump look inputs
  to log" button.
- Also record **u_ref**: the typical per-frame |value| of the horizontal look name while the user moves the mouse
  slowly. Part 2 never injects more than u_ref per frame, so the test can't turn faster than the user's own slow hand.

### Part 2: "Nudge test" (bounded, changes input values only)

- Horizontal and vertical action names picked in the window from the part 1 table (combo box), defaulting to the two
  `eIAKBMLook*` names if they were seen. Not usable until both are picked.
- **Trigger (user decision 2026-12-16): the "Nudge test" toggle is on and the right mouse button, the game's aim key,
  is held.** The aimbot will use the same trigger.
  - Read the button through the SDK's binding mechanism, not the OS: our own action added with
    `ZInputActionManager::AddBindings` (`ZInputActionManager.h:10`, called from `OnEngineInitialized` as FreeCam does at
    `FreeCam.cpp:136-147`) bound to `hold(ms,mb2)`, read each frame with `ZInputAction_Digital`. `mb2` is right mouse in
    FreeCam's bindings (`FreeCam.cpp:628`, with "RMB" in its controls table at `:68`).
  - Unverified: that an action we add on `mb2` sees the button while the game also uses it to aim, and doesn't take it
    away from the game. If it fails, the alternative is the game's own aim action, probably named `eIAKBMAim`
    (`Enums.h:8822`; the name is a guess from the look names matching their enum strings).
  - The window shows "aim key held: yes/no" live, so the user can check it before any turning happens.
- When right mouse goes down with the toggle on: wait for the aim-in camera move to settle (forward changes less than
  0.05 deg per frame for 5 frames, at most 0.5 s), then set target P = C + 10 m along the current forward turned 5 deg
  right (about world Z) and 3 deg up. Draw a marker "x" at P with the probe's existing `DrawText2D` markers. One nudge
  per press. The gain is measured in aim mode, which is the mode the aimbot will run in.
- Then: 6 frames of u = 0.5 · u_ref on horizontal only (gain and sign), 6 frames on vertical only, then the closed loop
  from section 4 with k = 0.3 and |u| ≤ u_ref.
- **Stops by itself** when both errors are under 0.3 deg, after 2 s, when total turn exceeds 15 deg, when the error grows
  for 6 frames in a row, or when a calibration pulse moves the camera less than 0.05 deg ("look input not consumed").
- **Stops at once** when right mouse is let go, when the toggle is unticked, on Insert (SDK UI gets focus; `OnDrawUI`
  gets `p_HasFocus`), on pause, menu or loading (published delta expires after about 50 ms without a frame update), and
  on scene clear.
- Shows and dumps: names used, g_yaw, g_pitch, frames to converge, final error, largest overshoot, calls per frame.

### Test script for the user (offline, Paris, standing in an open area)

1. Load the mission. Open the probe window, tick "Find look inputs", close the panel (Insert). Move the mouse slowly
   left and right for 3 seconds, then up and down for 3 seconds. Watch the list in the window.
2. Open the panel, press "Dump look inputs to log". If no name lit up while the mouse moved, stop here and paste the
   lines to Agent 0.
3. Pick the horizontal and vertical names (or keep the defaults), tick "Nudge test", close the panel. Hold right
   mouse: the window shows "aim key held: yes" and 47 aims as usual. Let go: "no".
4. Draw the pistol. Hold right mouse and keep holding. After 47 aims in, the view should turn a little right and up
   until the "x" sits on the crosshair, then stop. Fire one shot at a wall: the hole should be at the crosshair. Let go
   and do it once more.
5. Hold right mouse and let go at once: the turn stops. Open the panel, untick "Nudge test", close it, hold right
   mouse: 47 aims normally and nothing turns.
6. Tick "Nudge test" again. Hold right mouse and press Esc mid-turn: nothing turns in the pause menu, and nothing
   carries on after you resume.
7. Dump to log, quit to the main menu, load another mission: no crash, nothing turns by itself. Paste the
   `[AimAssist]` lines to Agent 0.

| What you see | What it means |
|---|---|
| A name lights up only while the mouse moves, one for each direction | Part 1 passes. |
| No name lights up | The game no longer reads look through this function. A is out, try B's read-only step. |
| Crash when ticking "Find look inputs" | Reading `m_szName` on a game call. Untick, report. A is out. |
| "aim key held" stays "no" while you hold right mouse | Our `mb2` binding doesn't see the button. Agent 1 switches to the game's aim action. Not a problem with A. |
| 47 stops aiming with right mouse while "Nudge test" is on | Our binding takes the button away from the game. Bug, report. |
| View turns to the "x" smoothly and stops by itself | A works. |
| Window says "look input not consumed", nothing moves | The camera doesn't use this value. A is out. |
| 47 walks or strafes during the nudge | Wrong name picked (movement, not look). Stop, report. |
| Turns, then snaps back | Something else drives the camera. Report the numbers. |
| Turns away from the "x" and stops | Sign bug. The error-growth check caught it. Report the numbers. |
| Wobbles around the "x" before stopping | Gain too high or camera lag. Report the numbers. |
| Shot lands away from the crosshair after a nudge | Camera and aim disagree. Unexpected for A. Report. |
| Keeps turning in a menu or after a pause | The delta didn't expire. Bug, report. |

Pass for A: steps 1, 3 and 4 behave as described, and steps 5 to 7 show no stray turning or crash.

## 6. What I read, and what I couldn't verify

### Read (all read-only)

- Notes repo: `PROJECT.md`, `docs/reviews/actor-camera-probe-impl.md` (sections 3, 4, 9), `docs/specs/box-esp.md`,
  `docs/specs/head-position-research.md`, `docs/version-check.md`, `docs/pattern-scan-head.md`,
  `docs/probe-dump-3.300.1.0.log`, `tools/verify_patterns.py` (which macros it scans).
- The game's current `HITMAN 3\ZHMModLoader.log` (read only, not changed): hook errors appear only for
  `EOS_Platform_Create`; none for `ZInputAction_Analog` or the other input and weapon hooks.
- SDK headers: `Hooks.h`, `Functions.h`, `Globals.h`, `Hook.h`, `EngineFunction.h`, `Glacier/ZInput.h`,
  `ZInputActionManager.h`, `ZHM5InputManager.h`, `ZHitman5.h`, `ZCameraEntity.h`, `ZFreeCamera.h`, `ZSpatialEntity.h`,
  `ZMath.h` (matrix row names, `EulerAngles`, `Quat`), `ZItem.h` (weapon), `ZRender.h` (camera constants),
  `Enums.h` (`InputControlNamesp_eHM5InputAction`, `EHM5GameInputFlag`, `ECameraAssistanceMode`,
  `EAimAssistActivationState`, `ECameraControls`, `ECameraState`).
- SDK source: `Hooks.cpp`, `Functions.cpp`, `HookImpl.h` (hooks install at construction, shared lock per call),
  `ModLoader.cpp` (detours cleared on unload), `ImGuiRenderer.cpp` (keyboard blocked while the SDK UI has focus).
- Mods: `FreeCam` (whole file), `Noclip`, `Player` (recoil, fire, rapid-fire detours), `Editor` (track cam,
  `SetPlayerControlActive`, asset preview camera), `Hitmen` (input replication; networked, not built), `Clumsy` and
  `QuickSave` (input action calls), our `AimAssist` (frame update registration, camera read).
- Git: `git log --all -S` for `SGameInput`, `m_pCharacterInputProcessor`, `ZInputAction_Analog`, `m_rMainCamera`,
  `ZHM5MainCamera`, `LookHorizontal`, `TurnCamera`, `s_BlockedInputs`, `m_fYaw`, `m_fPitch`, `CameraControl`,
  `GetInputControlForLocalPlayer`, `m_vRecoil`, `ZHM5WeaponRecoilController_RecoilWeapon`,
  `ZHM5ItemWeapon_FireProjectiles`, `ZFreeCameraControlEditorStyleEntity_Rotate`. `git show` of `e21cd642`,
  `bc8862ac`, `4b4a920b`, `afb1c7e6`, `77789338`, `21831811`, `a755cf61`, `532bce77`, `cc5760c8`. `git log -L` on the
  `Hooks.h` Analog line. `git log -- ZHitman5.h`, `-- Mods/Hitmen`. `git merge-base --is-ancestor` (`77789338` and
  `21831811` are in `a3e3621f`). `git diff --stat a3e3621f master`. The old `aimassist` branch has only a stub.

### Read in source (facts)

- `Hooks::ZInputAction_Analog` is a `float(ZInputAction*, int32_t)` hook; the SDK installs every `PATTERN_HOOK` when it
  loads, whether or not a mod adds a detour. `Functions::ZInputAction_Analog` calls the same patched address, so our own
  calls to it would also pass through our detour.
- A detour can call the original and return a changed value: `Player.cpp:676-693` and `:695-715` do it.
- FreeCam's `ZInputAction_Digital` detour reads `th->m_szName` of every call and compares names (`FreeCam.cpp:516-524`).
- From `e21cd642` (2022-10-17) to `4b4a920b` (2023-08-22) the SDK's `ImGuiRenderer` detoured `ZInputAction_Analog` and
  returned `0.0` for `eIAKBMLookHorizontal`, `eIAKBMLookVertical`, `AnalogRight*`, `eIAStickRight*` and others, with the
  comment "Don't allow moving the camera / character while the imgui overlay has focus". `TurnCamera` and `TiltCamera`
  were added in `bc8862ac`. It was replaced by `InputActionManager->m_bEnabled = !focus` in `4b4a920b`.
- Until `77789338` (2026-08-14) the SDK declared the return type as `double`. The same day `21831811` made FreeCam read
  real per-frame mouse deltas through `Analog` (`MousePosX=rel(ms,x)`, `FreeCam.cpp:549-550`, `:617-619`).
- No SDK mod writes the gameplay camera. FreeCam and Editor swap the render source to the free camera and switch 47's
  input off with `ZHM5InputControl::m_bActive`.
- `ZHM5MainCamera` is forward-declared only. `SGameInput` has 72 floats with no index mapping in the SDK.

### Guesses (not proven)

- That the current game still routes hero mouse and stick look through `ZInputAction::Analog` under those names. The
  2022 block list is the evidence. That it worked then is an inference: the maintainer kept it for ten months and
  extended the list once. It was zero-only, which a `double`/`float` mismatch can't break, so it says nothing about
  non-zero values. FreeCam's 2026 use suggests non-zero values come back right with `float`.
- That the hero look value is a per-frame mouse delta (like `rel(ms,x)` in FreeCam's bindings) and not a rate.
- That the game ignores look input in cutscenes and clamps it in cover and on ladders.
- That the aim follows the hero camera, so turning the camera through input keeps shots on the crosshair.
- That the hero camera recomputes its transform every frame (why C is expected to snap back).
- That an `AddBindings` action on `hold(ms,mb2)` reads right mouse during gameplay without stealing it from the game's
  aim, and that the game's own aim action is named `eIAKBMAim`.
- That `SGameInput` is refilled every frame and holds the look axes somewhere in its 72 floats.

### Could not verify

- Anything in the running game. Nothing was run.
- Which thread calls `ZInputAction::Analog`, how many times per frame per name, and where that falls relative to our
  frame update.
- The look gain (degrees per unit), any smoothing the game applies, and how they change when aiming or scoped.
- `ZHitman5` + 0x810 and `ZCharacterInputProcessor` + 0x18 on 3.300.1.0.
- `ZHM5InputControl::m_bActive`'s offset: the header says `PAD(0x138)` but the comment says 0x130 (`ZHM5InputManager.h`).
  Not used by this plan.

## 7. Questions for the user (answered 2026-12-16)

1. Mouse or controller? **Mouse.** Part 1 still lists every name, but part 2 targets the mouse-look names.
2. Which key triggers the nudge? **Hold right mouse (the aim key) while the toggle is on**, the same trigger the
   aimbot will use. No extra hotkey. Section 5, part 2 is written for this.
