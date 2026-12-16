# Aim nudge test: implementation report (Agent 1)

Date: 2026-12-16. Spec: `docs/specs/aim-apply-research.md` section 5 (design), section 4 (math), section 2 (hook
sources). Prompt: `docs/handoff-prompts/agent-1-aim-nudge-test.md`. SDK clone branch: `aimtest`, made from `esp` at
`cfaf2fb9` (local only, never pushed, no upstream set). Game targeted: 3.300.1.0. Nothing was run in the game.

## 1. Built / not built

**Built.** Branch `aimtest` at `1d783e49`, preset `x64-Release`, incremental build.

- Command (Git Bash): `PATH="$HOME/.cargo/bin:$PATH" RUSTUP_TOOLCHAIN=nightly cmd //c "C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\build-aim.bat"`
- Run after each commit, so each commit builds on its own. Each time: `BUILD OK`, exit 0, zero `warning C` lines.
- DLL: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\_build\x64-Release\Mods\AimAssist\AimAssist.dll`.
  Imports only `ZHMModSDK.dll` and `kernel32.dll` (`dumpbin /dependents`), as before.
- The build also relinks `ZHMModSDK.dll` (the Rust header step reruns every build). The SDK source is unchanged
  since `a3e3621f`, so the SDK DLLs in the game folder don't need replacing.
- Not installed. Install steps are in section 9.

## 2. What I changed

Commit range for Agent 2: **`cfaf2fb9..1d783e49`** (`esp..aimtest`) in
`C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`. All commits signed (`G`), no trailers.

| Commit | What |
|---|---|
| `423b5e85` | Part 1: the `ZInputAction::Analog` detour (read-only), the 64-slot name table, u_ref, the window list and "Dump look inputs to log" |
| `fcf0d53d` | Our `hold(ms,mb2)` action through `AddBindings`, the live "aim key held" line, the two look-name pickers |
| `39250ba0` | Part 2: the nudge test (settle, calibrate, closed loop, every stop), the delta in the detour, the scene-clear detour, the "x" marker, "Dump nudge result to log" |
| `1d783e49` | Fix found during the final check: u_ref only samples frames where the horizontal value is more than twice the vertical one |

Files: only `Mods/AimAssist/Src/AimAssist.h` and `AimAssist.cpp` (+1,433, -1). Probe and ESP code paths are
unchanged. The only edits to shared functions are a call or two at the top of `OnFrameUpdate`, `OnDrawUI`,
`OnDraw3D`, a third menu button, and the new `Init()`.

### Design

- **New window, "AIM NUDGE TEST"** (its own menu button, like BOX ESP). Top half: part 1. Bottom half: part 2.
  Deviation from "extend the probe window", see section 6.
- **Threads.**
  - Detour: runs on whatever thread calls `Analog` (unknown). It reads only atomics, our own slot table (a ready
    slot's name never changes), and `th->m_szName`. It calls no game function except the original, and no ImGui.
  - Game thread (`OnFrameUpdate`, `eUpdatePlayMode`): per-frame stats, u_ref, the right-mouse read (`Digital`),
    the camera read, the whole nudge state machine. It publishes the delta through atomics.
  - Render thread: the window, the "x" marker. It reads atomics and copies the status under a short mutex.
- **Hooks.** Both are added in the new `AimAssist::Init()` and removed by the SDK on unload
  (`ModLoader.cpp:345`):
  - `Hooks::ZInputAction_Analog`: the look-input finder and the nudge delta.
  - `Hooks::ZEntitySceneContext_ClearScene`: always `Continue`. It only zeroes the output and raises a stop flag
    (the Player and FreeCam pattern).
- **Detour logic** (`AimAssist.cpp`, `DEFINE_PLUGIN_DETOUR(AimAssist, float, ZInputAction_Analog, ...)`):
  1. "Find look inputs" off and no nudge output: `return Continue` at once. That is the state with every toggle off.
  2. Null `th` or null `m_szName`: `Continue`.
  3. Copy the name: at most 47 bytes, up to the first NUL (no `strlen` on the game pointer), non-printable bytes
     become `?`, plus an FNV-1a hash.
  4. If a nudge output exists, look up the delta (section 5, "Delta lookup"). If we neither record nor add:
     `Continue`.
  5. Otherwise call the original once and record the **raw** value, so the table and u_ref never see our delta.
     Return `raw + delta` for the two nudge names while the output is fresh, the raw value otherwise. This is the
     `CallOriginal` then `HookResult<float>(HookAction::Return(), value)` pattern.
- **Name table.** 64 fixed slots inside the plugin object, never cleared, filled in order. A slot holds the name, a
  call counter and a per-frame peak (both atomics written by the detour), plus one-second totals.
  - Claiming is lock-free. An empty slot is taken with one `compare_exchange` (Empty, then Writing, then Ready).
  - A slot another thread is still writing ends that one call's search. So there are no duplicates and no gaps.
  - A name takes a slot on its first non-zero value, so the slots go to names that actually moved. From then on
    every call counts.
  - Once a second the game thread publishes calls per frame and the peak |value| of the window that just ended.
- **Chosen names** are slot indices in atomics (-1 = none). When `eIAKBMLookHorizontal` / `eIAKBMLookVertical` are
  first seen and nothing is picked yet, the game thread picks them.
- **u_ref** is the median of the last 128 per-frame peaks of the chosen horizontal name, kept in a fixed ring. A
  frame counts only if that peak is above 0 and more than twice the vertical name's peak in the same frame (a
  sideways move). It needs at least 30 such frames, else 0 = not measured.
  - It is sampled only while "Find look inputs" is on and "Nudge test" is off. It is frozen during the test.
  - Changing the horizontal name resets it.
- **Aim key.** `OnEngineInitialized` calls
  `ZInputActionManager::AddBindings("AimAssistInput={AimAssistAimKey=hold(ms,mb2);};")`, as FreeCam does at
  `FreeCam.cpp:136-147`. It checks `Globals::InputActionManager`, `InputActionManager_BindMem` and
  `InputActionManager_Seq` for null first. The result is logged.
  - The game thread reads it with `Functions::ZInputAction_Digital->Call(&m_AimKeyAction, -1)`, using our own
    `ZInputAction` member.
  - It is read while the nudge window is open or "Nudge test" is ticked, and shown live as
    "Aim key (right mouse) held: yes/no".
- **Nudge state machine** (game thread): Idle, then Settling, CalibrateYaw, CalibratePitch, ClosedLoop, then Stopped.
  - **Press.** A new right-mouse press with the toggle already on (since the previous frame) and the SDK UI not
    focused. One nudge per press. Ticking the toggle while holding, or holding through a pause, starts nothing.
  - **Start checks** (the game thread repeats the window's checks): two different names picked, u_ref measured,
    camera usable. If one fails, the status shows "can't start: ...".
  - **Settling.** Waits until the forward moves less than 0.05 deg per frame for 5 frames, or 0.5 s pass.
  - **Calibration and target.** The target P is set, then each axis gets: 6 frames of 0.5 u_ref, 3 frames of 0,
    then a measurement.
  - **Closed loop.** u = clamp(0.3 e / g, ±u_ref) per axis.
  - **Marker.** The "x" (cyan, `DrawText2D` like the probe's markers) shows from the end of settling until right
    mouse is let go.
- **Published delta.** Two `atomic<float>` and a `steady_clock` stamp (`atomic<int64_t>`, 0 = no output). Every
  publish stores the deltas first, then the stamp. A stop stores 0, 0, then stamp 0.

## 3. Conventions and math

Stated in comments above `ReadCameraPose`, `MakeNudgeTarget`, `ComputeAimError`, `StepCalibration` and
`StepClosedLoop`.

- **Conventions and validity.** Metres, world Z up. Camera forward F = -ZAxis/|ZAxis|, right R = XAxis/|XAxis|,
  position C = Trans, all from the raw `m_mTransform` of `GetCurrentCamera()`, the probe's read
  (`actor-camera-probe-impl.md` sections 3 and 9). The camera is usable only if:
  - the matrix is finite;
  - |Z| and |X| are at least 1e-6;
  - |R.z| < 0.1 (small roll);
  - |pitch| ≤ 80 deg (spec section 4).
- **Angles, in degrees.** Yaw ψ = atan2(F.y, F.x), pitch θ = asin(clamp(F.z)). `WrapDegrees` = `remainder(a, 360)`,
  into [-180, 180].
- **Angle between two forwards** = atan2(|a × b|, a · b). acos would lose the 0.05 deg the settle check needs in
  float.
- **Target.** P = C + 10 m · (cos θt cos ψt, cos θt sin ψt, sin θt), with θt = θ + 3 and ψt = ψ ± 5.
  - The ± is the side the camera's own right axis points to: sign of wrap(ψ_R - ψ).
  - So the spec's derived "turning right lowers ψ" is not relied on (spec section 4 says not to).
- **Errors, every frame, from the current C** (the camera orbits): d = P - C (needs |d| > 0.5 m),
  e_yaw = wrap(atan2(d.y, d.x) - ψ), e_pitch = asin(d.z/|d|) - θ.
- **Gain.** g = (camera turn over the 9 calibration frames) / (6 · 0.5 u_ref), per axis, with its sign.
  - Yaw uses the wrapped ψ change, pitch the θ change.
  - The other axis's change during each pulse is kept too (cross-coupling).
- **Closed loop.** u_h = clamp(0.3 e_yaw / g_yaw, -u_ref, u_ref), same for vertical. Safe division: a gain only
  exists if its pulse turned the camera by at least 0.05 deg.

Checked with a scratch Python model of the same state machine (not in any repo):

- Camera turn = gain × input, with 1 to 3 frames of latency.
- Both gain signs, u_ref from 2 to 40, 60 fps.
- With and without the orbit (camera 4.1 m behind a pivot, as in the probe dump).

| Case | Result |
|---|---|
| Measured gain vs true gain, latency 1 to 3 | Exact (ratio 1.000). Without the 3 zero frames, latency would bias it low. |
| Convergence, gain ±0.05 deg/unit, u_ref 2 to 40 | Converges in 9 to 87 loop frames. The growth check never trips. |
| Orbit 4.1 m | The 10 m target needs about 8.5 deg of real turn for 5 deg of measured error. The loop is slower (effective k about 0.18), still converges. |
| Very slow u_ref (0.044 deg per frame of turn) | Hits "2 s elapsed" partway. It is a turn-speed cap by design (|u| ≤ u_ref). |
| Game-side input smoothing, time constant about 5 frames | Gain measured 0.6 to 0.7 of true, the loop wobbles, the growth check stops it. |
| Largest overshoot with latency 3, u_ref 40, no orbit | 3.7 deg. With the orbit, under 0.6 deg. |

## 4. Self-check

| Check | Result |
|---|---|
| Null checks, detour | `th`, `th->m_szName`. Slot indices range-checked and slot state checked (`FindReadyName`) before a name is compared. |
| Null checks, game thread | `GetCurrentCamera` result. The three input-manager globals before `AddBindings`. `Digital` is only called if `AddBindings` returned true. |
| Non-finite values | NaN never claims a slot or becomes a peak (`fabs(NaN) > 0` and `NaN > x` are false). u_ref must be finite and > 0 to start. The camera matrix and lengths are checked finite. Roll, pitch, distance and total turn tests are written so NaN fails or stops. A non-finite delta is never added. |
| Loop bounds | Slot loops: `m_LookInputs.size()` (64). Name copy: 47 bytes. u_ref ring: 128. Trace: 512 rows, stops appending when full. Calibration: 9 frames per axis. Closed loop: 2 s, 15 deg and 6-frame growth limits. |
| No pointers across frames | None kept. Slots hold copied names. Chosen names are indices. The camera is re-read every frame. P is a world point (`SVector3`). |
| No per-frame heap allocation in the game-thread and detour paths | Fixed arrays in the plugin object (table about 5 KB, trace 16 KB), `std::array` copies on the stack (u_ref median). The window formats small `std::string`s like the probe window does (mostly short enough to stay off the heap). The dump buttons allocate (render thread, on click only). |
| Locking | Detour: no locks (atomics only). Status and trace: one short `m_NudgeMutex` scope per game-thread frame, one per render frame for the window and one for the marker. No game call and no ImGui call while holding it. |
| Files in scope | Only `Mods/AimAssist/Src/AimAssist.h` and `.cpp` (`git diff --stat cfaf2fb9..1d783e49`). |
| Game-memory writes | **One besides the hook's return value:** `AddBindings` (prompt-mandated, the FreeCam mechanism) adds to the input manager's bind memory counter, sets its current block pointer to the root, parses our block into the action tree and increments the binding sequence number. `Digital` writes only our own `ZInputAction` member's `m_pkMap`/`m_iSeq`. Nothing else is written. **Agent 2: please look at this one.** |
| OS input | None. No `SendInput`, no hooks, no raw input. Right mouse is read only through the game's own input system. |
| Online | Nothing touches the network or online features. `Mods/Hitmen` not touched or built. |
| Off by default | `m_FindLookInputs` and `m_NudgeEnabled` start false. Both off means the detour's first branch returns `Continue` after two atomic loads. The binding itself is added at engine init regardless (section 6, D11). |
| Behaviour kept | Probe window and markers, box ESP (defaults off, 60 m, red, F11, thread split, locking, 200 ms), NaN-safe checks, loop bounds. Values for every action other than the two chosen names are never changed. Those two change only while a nudge is publishing a fresh delta. |

## 5. How each stop is implemented

After any stop, `ClearNudgeOutput()` has run: deltas 0, then stamp 0. A detour call that **starts** after it adds
exactly 0 (stamp 0 means "no output"). A call already past its stamp check when the stop lands can still add the
last delta once. That is a nanosecond-scale window, and the value is bounded by u_ref.

**Delta lookup in the detour.** Every call checks, in order:

- the stamp is not 0;
- "Nudge test" is ticked (atomic);
- the SDK UI doesn't have focus (atomic);
- the stamp is at most 50 ms old;
- the name equals one of the two nudge slots' names.

The first two of these, plus the stamp age, stop the delta even if the game thread never runs again.

| Stop | Where | How |
|---|---|---|
| Both errors under 0.3 deg | `StepClosedLoop` | Checked each loop frame before output. Reason "done: both errors under 0.3 deg", frames to converge recorded. |
| 2 s elapsed | `StepNudge` | `now - m_CalibrationStart > 2 s`, from the end of settling (settling has its own 0.5 s cap). |
| Total turn over 15 deg | `StepNudge` | Angle between the forward at the end of settling and now, every frame from then on (calibration included). |
| Error grows 6 frames in a row | `StepClosedLoop` | |e| = hypot(e_yaw, e_pitch) larger than last frame's, 6 frames in a row, closed loop only. |
| Calibration pulse under 0.05 deg | `StepCalibration` | "stopped: look input not consumed", which pulse. |
| Right mouse released | `UpdateNudge` | `Digital` on our action reads false. Next game-thread frame. |
| Toggle off | Detour + `UpdateNudge` | Detour stops adding at once (`m_NudgeEnabled`). Game thread ends the run next frame. |
| SDK UI focus (Insert) | Detour + `UpdateNudge` | `m_UiHasFocus`, stored at the top of `OnDrawUI` (render thread), checked by the detour at once and by the game thread next frame. Checked before the button, because a focused panel also makes the key read "released". |
| Pause, menu, loading | Detour + `UpdateNudge` | `eUpdatePlayMode` stops, so the stamp ages past 50 ms and the detour adds 0. When updates come back after a gap over 100 ms, the run ends ("game updates paused"). A new nudge needs a new press. |
| Scene clear | `OnClearScene` detour + `UpdateNudge` | The detour zeroes the output at once and sets a flag. The game thread ends the run on its next frame. |
| Plugin unload | SDK + destructor | `UnloadMod` removes our detours (exclusive hook lock, so it waits for calls in flight) before deleting the plugin. The destructor zeroes the output too. |
| Camera unusable mid-nudge | `StepNudge` | Not finite, zero axis, roll or pitch out of range: "stopped: camera not usable" plus the reason. |

## 6. Deviations from the spec, and why

| # | Spec | Built | Why |
|---|---|---|---|
| D1 | Extend the probe window | Separate "AIM NUDGE TEST" window and menu button | Keeps the probe window and its code paths untouched (a must-not-change). The probe's per-frame actor scan and sort don't run during the test. The new controls would otherwise sit under a 15-row actor table. |
| D2 | Read right mouse "each frame" when nudging | Read while "Nudge test" is ticked **or** the window is open | So the user can check "aim key held" with nothing armed (test step 3). Reads only our own action. |
| D3 | 6 frames horizontal, then 6 vertical | 6 pulse frames + **3 zero frames** per axis before measuring | One or two frames of latency would cut the measured gain and leak the yaw tail into the pitch pulse. The model in section 3 shows the 3 frames give the exact gain at latency 1 to 3. Calibration takes 18 frames instead of 12. |
| D4 | "Typical" per-frame value for u_ref | Median of the last 128 sideways frames (horizontal peak above 0 and more than twice the vertical peak), at least 30, frozen while "Nudge test" is on | The spec named no statistic. The median ignores a few fast flicks. An up-down hand move leaks small horizontal values on many frames; counting those would pull u_ref low, shrink the calibration pulse and could fake "look input not consumed" (fixed in `1d783e49`). Freezing keeps the bound fixed during a nudge. |
| D5 | Peak over the last second | Peak and calls per frame of the last full one-second window, updated once a second | No ring per slot. Same information, a second behind. |
| D6 | A slot per name seen | A slot per name on its **first non-zero value** | 64 slots could fill with names that never move (the game polls many analog actions). Calls per frame count from that first value. |
| D7 | Stop on pause via the 50 ms expiry | 50 ms expiry **plus** "a game-thread gap over 100 ms ends the run" | The expiry alone would let the run continue after the pause (spec test step 6). 100 ms, not 50, so one slow frame doesn't end a nudge. |
| D8 | 2 s / 15 deg | Counted from the end of settling | Settling is the game's own aim-in move, capped at 0.5 s. Counting from the press would eat the turning time. |
| D9 | Error grows 6 frames | Closed loop only, on hypot(e_yaw, e_pitch) | Calibration pulses may move away from the target by design. |
| D10 | Scene clear stops | A `ZEntitySceneContext_ClearScene` detour, `Continue` only | The spec names the stop, not the mechanism. This is the FreeCam/Player pattern. |
| D11 | (Prompt) `AddBindings` in `OnEngineInitialized` | As asked | Consequence: our right-mouse action exists from engine start even with every toggle off. If it takes the button from the game, aiming breaks with this DLL installed even with everything off. Test step 3 checks this before anything is ticked. Making it lazy would mean parsing bindings mid-game, an untested path. |
| D12 | Show and dump the listed numbers | Also: each pulse's cross-axis change, "your mouse input" (largest raw value on the two names while adding), seconds since the press, a per-frame trace (up to 512 rows: phase, camera yaw/pitch, errors, added values) and a second button "Dump nudge result to log" | The trace shows latency, overshoot and wobble frame by frame, which the aimbot spec needs. "Your mouse input" flags a calibration spoiled by the user moving the mouse. |
| D13 | Marker "x" | Cyan "x" | Different from the probe's green/red/yellow markers. |

Not built (prompt rule): the game-aim-action fallback. The `AddBindings` route could be built from source, so the
fallback was not triggered. `eIAKBMAim` does exist (`Enums.h:8822`, value 196), so the fallback is available if
test step 3 shows "no". A cheap next step would be a second, read-only "game aim action held" line through `Digital`
with a `ZInputAction("eIAKBMAim")`.

### Spec citations checked

All checked in the real source on `esp`/`aimtest`.

Correct:

- `Hooks.h:173`, `Hooks.cpp:210-215` and `Functions.cpp:76-81` (same pattern bytes).
- `ZInput.h:40-49`.
- `Enums.h:8822` (`eIAKBMAim`), `:8860-8861` (right stick), `:8870-8871` (`eIAKBMLook*`).
- `FreeCam.cpp:115`, `:136-147`, `:628` (`ActivateRotate=hold(ms,mb2)`), `:68` ("RMB").
- `ZInputActionManager.h:10`.
- `ModLoader.cpp:345` (`ClearDetoursWithContext` in `UnloadMod`).
- `AimAssist.cpp:641-643` on `esp`.
- `HookImpl.h:386-392`, `:613-618`.
- `ImGuiRenderer.cpp:1366` sets `InputActionManager->m_bEnabled = !s_HasFocus` (relevant: the game gets no input while
  the panel has focus).

Wrong or loose:

- **`Player.cpp:676-693` is the wrong example.** It is the *void* `RecoilWeapon` detour (`677-693`), which calls the
  original and returns no value. The "call the original, return a value" pattern is `FireProjectiles`,
  `Player.cpp:695-715`.
- **`Player.cpp:30-36` is loose.** `Player::Init` is lines 20-38, with the `AddDetour` calls at 21-37.

## 7. Cost per frame

Estimates from the code, not measured.

- **Everything off** (the default):
  - Detour, per `Analog` call: two atomic loads, then `Continue`.
  - Game thread, per frame: the table harvest loop stops at the first empty slot (no work until "Find look inputs"
    was used; at most 64 slots × 2 atomic exchanges after). Then a handful of atomics, plus one mutex lock and a
    copy of the about 200-byte status.
  - `Digital` is not called unless the window is open.
- **"Find look inputs" on**, per `Analog` call: copy and hash at most 47 bytes, scan at most 64 slot hashes, call the
  original, one atomic add, one compare-exchange max. Roughly 100 to 300 ns. Calls per frame are unknown (the
  window will show them): at a few hundred calls, tens of microseconds per frame.
  - Game thread: the harvest plus, on frames where the horizontal name moved, an `nth_element` over at most 128
    floats (about a microsecond).
- **Nudge running**:
  - Game thread: one camera read, about a dozen trig calls, one trace row under the lock.
  - Detour: the name copy, the clock read and two name compares, for every `Analog` call while the output is fresh.
  - Under a millisecond per frame in every case, likely a few tens of microseconds.

## 8. Assumptions still unverified

| Assumption | What I rely on | How the test exposes it |
|---|---|---|
| The look names still reach `Analog` | SDK history (2022-2023) | Step 1: no name lights up while the mouse moves. |
| Our `hold(ms,mb2)` action reads right mouse during play | `AddBindings` as FreeCam uses it. No SDK mod reads `mb2` this way during gameplay; FreeCam's `mb2` is in the free camera's own bindings. | Step 3: "held" stays "no". |
| Our action doesn't take right mouse from the game | Nothing in the SDK suggests a binding consumes input, but nothing proves it | Step 3: 47 doesn't aim. This would happen with the toggles off too (D11). |
| `AddBindings` at engine init is safe on 3.300.1.0 | FreeCam does it, but FreeCam isn't installed here, so this path has never run on this install | Crash or log line "aim key binding ... failed" at start. |
| The game's input manager doesn't drop our block later (e.g. after a controls change in options) | Unknown | "held" stops working after changing controls. |
| A look value is a per-frame mouse delta and the game reads it at about our frame rate | FreeCam's `rel(ms,x)` | "Calls per frame" far from 1, an odd gain, or wobble in the trace. |
| The camera turns from the input and aim follows the camera | Spec section 2, guess | Step 4: shot not at the crosshair, or "snaps back". |
| The detour's thread and timing (one frame of latency) | Unknown | Trace: frames between the first non-zero "added" value and the camera starting to move. |
| `OnDrawUI` keeps `m_UiHasFocus` current | It doesn't run while F11 hides the UI | With the UI hidden by F11 while the panel was focused, nudges stay blocked until the UI is shown again. With the UI hidden while not focused, nudges run but the "x" isn't drawn (`OnDraw3D` doesn't run either). |

## 9. Install steps for the user

Not done. I don't touch the game folder unless you say so. Only the mod DLL changed: the SDK DLLs in the game
folder stay as they are (same SDK source).

1. Close the game.
2. Back up `C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail\mods\AimAssist.dll` (copy it somewhere).
3. Copy `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\_build\x64-Release\Mods\AimAssist\AimAssist.dll` over it.
4. Start the game offline as before.

This DLL also contains the box ESP (off by default) and the probe.

## 10. Untested

- Nothing has run in the game. "Built" means it compiles and links with no warnings.
- Everything in section 8.
- Frame rate with "Find look inputs" on (calls per frame unknown).
- Below about 20 fps the 50 ms expiry can lapse between frame updates. The delta would then reach the game only
  part of the time, which makes the gain look small or trips "look input not consumed". Test at normal frame rates.
- Controller input (spec: mouse only).
- Mod unload or reload from the SDK mod menu mid-mission. Our binding block stays in the game's action map after an
  unload, and it may point into the unloaded DLL's string (FreeCam has the same pattern). Don't unload AimAssist
  mid-mission.
- Scoped weapons, cover, ladders, cutscenes (optional checks, not in the script).

**Least sure about:** the right-mouse binding. No running SDK code reads `mb2` through `AddBindings` during
gameplay, it is live from engine start whatever the toggles say, and if it takes the button from the game the user
loses aiming with this DLL installed. Test step 3 is there to catch exactly that, before anything can turn.

## 11. In-game test script

Offline, Paris, standing in an open area, mouse (not controller). Spec section 5 steps 1 to 7, adjusted to what was
built.

The game gets no mouse input while the SDK panel has focus. Every "move the mouse" or "hold right mouse" step
starts with the panel closed (Insert). The windows stay on screen, faded. Keep the SDK UI visible (don't press F11),
or the "x" won't be drawn.

1. Load the mission. Press Insert, click **AIM NUDGE TEST**, tick **Find look inputs**, press Insert to close the
   panel. Move the mouse slowly left and right for 3 seconds, then up and down for 3 seconds.
   - Names appear in the list while they move. Yellow ones are names from SDK history.
   - The u_ref line goes from "not measured yet (n of 30 ...)" to a number.
2. Press Insert, click **Dump look inputs to log**. If no name lit up while the mouse moved, stop here and paste the
   `[AimAssist]` lines to Agent 0.
3. Check the aim key with nothing armed ("Nudge test" still unticked).
   - The two pickers should show `eIAKBMLookHorizontal` and `eIAKBMLookVertical`, picked automatically if seen. If
     not, pick the name that lit up for left-right and the one for up-down.
   - Close the panel. Hold right mouse: the window says "Aim key (right mouse) held: yes" and 47 aims as usual. Let
     go: "no".
4. Press Insert, tick **Nudge test**, close the panel. Draw the pistol.
   - Hold right mouse and keep holding. Keep your hand off the mouse.
   - After 47 aims in, a cyan "x" appears a little right of and above the crosshair. The view turns until the "x"
     sits on the crosshair, then stops. The status says "stopped, done: both errors under 0.3 deg". It should take
     well under 2 seconds.
   - Fire one shot at a wall: the hole should be at the crosshair.
   - Let go (the "x" disappears) and do it once more.
5. Hold right mouse and let go at once: the turn stops ("stopped: right mouse released"). Press Insert, untick
   **Nudge test**, close the panel, hold right mouse: 47 aims normally and nothing turns.
6. Tick **Nudge test** again and close the panel. Hold right mouse and press Esc mid-turn.
   - Nothing turns in the pause menu.
   - Nothing carries on after you resume ("stopped: game updates paused ..."). Let go and press again for a new
     nudge.
7. Press Insert, click **Dump look inputs to log** and **Dump nudge result to log**. Quit to the main menu and load
   another mission: no crash, nothing turns by itself. Paste the `[AimAssist]` lines to Agent 0. The log is
   `HITMAN 3\ZHMModLoader.log` (game root, not `Retail`), wiped at every launch, so copy it before relaunching.

| What you see | What it means |
|---|---|
| A name lights up only while the mouse moves, one for each direction | Part 1 passes. |
| No name lights up | The game no longer reads look through this function. A is out, try B's read-only step. |
| Crash when ticking "Find look inputs" | Reading `m_szName` on a game call. Untick, report. A is out. |
| Log says "aim key binding (hold right mouse): failed", or the window says the binding failed | `AddBindings` failed. Report. |
| "aim key held" stays "no" while you hold right mouse, panel closed | Our `mb2` binding doesn't see the button. The next build would read the game's aim action (`eIAKBMAim`, in the enum). Not a problem with A. |
| 47 doesn't aim with right mouse with this DLL installed (even with Nudge test off) | Our binding takes the button from the game. Bug, report. |
| Status "can't start: ..." | Follow the message: pick both names, measure u_ref (step 1), or the camera reason shown. |
| View turns to the "x" smoothly and stops by itself, "done" | A works. |
| "look input not consumed" and nothing moves | First check u_ref in the dump. If it is tiny next to the peak values in the look-input list, redo step 1 with a steadier left-right move and retry. If it fails again with a sensible u_ref, the camera doesn't use this value: A is out. |
| "stopped: 2 s elapsed", the view turned part of the way | Turning works but slowly: u_ref is small (very slow mouse in step 1). Report the numbers. Optional retry: untick Nudge test, move the mouse a little faster for 3 seconds, tick it again. |
| 47 walks or strafes during the nudge | Wrong name picked (movement, not look). Stop, report. |
| Turns, then snaps back | Something else drives the camera. Report the numbers. |
| Turns away from the "x" and stops ("error grew 6 frames in a row") | The gain or sign came out wrong. Report the numbers. |
| Wobbles around the "x", then stops (often "error grew 6 frames in a row") | Gain too high, camera lag or game smoothing. Report the numbers (the trace shows it frame by frame). |
| "stopped: total turn over 15 deg" | Turned much further than planned. Report the numbers. |
| "Your mouse input while it ran" is not 0 | You moved the mouse during the nudge. The gain may be off. Retry hands off. |
| Shot lands away from the crosshair after a nudge | Camera and aim disagree. Unexpected for A. Report. |
| Keeps turning in a menu or after a pause | The delta didn't expire. Bug, report. |

Pass for A: steps 1, 3 and 4 behave as described, and steps 5 to 7 show no stray turning or crash.

## In-game results (2026-12-16)

Log copy: `docs/logs/2026-12-16-nudge-test-ZHMModLoader.log` (dumped by the user at 16:43).

- Part 1 (look inputs): PASS. Names seen: `eIAKBMLookHorizontal`, `eIAKBMLookVertical` (both "SDK history name"), plus
  `KBMMousePosX/Y`, `KBMMouseMotionX/Y`. 1 call per frame each. Peaks show 0 only because the dump was taken with the
  panel open and the mouse still. u_ref 30, measured from 128 moving frames.
- Aim key binding: "added" in the log.
- The nudge DID run once (the user went past step 3 before this was recorded; Agent 2 hadn't reviewed it). Result:
  "stopped, done: both errors under 0.3 deg", 0.259 s after the press, 14 closed-loop frames, no overshoot, total
  turn 8.50 deg. Measured gains: -0.0645 deg per unit (yaw), -0.0582 deg per unit (pitch). Final error yaw -0.055,
  pitch 0.246 deg. User mouse input during run: 0. So approach A (adding to the look actions in `ZInputAction::Analog`)
  works: the game turns its own camera, one call per frame per axis.
- Not yet reported by the user: "aim key held" yes/no readout, that 47 still aims normally with right mouse, shot
  placement, steps 5 and 6 (release, Esc mid-turn), leaving to the menu and loading another mission.
