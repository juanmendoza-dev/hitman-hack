# Aimbot v1 (head, hold right mouse): implementation report (Agent 1)

Date: 2026-12-16. Spec: `docs/specs/aimbot.md` (approved, with the user's answers). Prompt:
`docs/handoff-prompts/agent-1-aimbot.md`. SDK clone branch: `aimbot`, made from `aimtest` at `1d783e49` (local only,
never pushed, no upstream set). Game targeted: 3.300.1.0. Nothing was run in the game.

**Update 2026-12-17:** sections 1 to 10 describe `3585b1ee`, the build Agent 2 reviewed (`aimbot.md`). Section 12
lists the fixes for Agent 2's findings A1 to A7 (`3585b1ee..d94a2038`). The two claims Agent 2 found wrong (sections
3 and 4) are corrected in place. The test script (section 11) and the rows of sections 8 and 10 about the F5 lifetime
are updated to the fixed build.

**Update 2026-12-17 (hard lock):** section 13 covers `d94a2038..4827dc27`: the hard lock (the mouse can't pull the
view off while locked), the faster lock-on, the model numbers before and after, every path where the game gets a
value other than the user's, and a new test script (13.10). Where sections 1 to 12 disagree with it, section 13 is the
current build.

**Update 2026-12-17 (fight tracking):** section 14 covers `4827dc27..8ee256b1` on branch `aimtune`: the diagnosis of
the ten-NPC fight, auto switch after a kill, lead for moving targets, a cost readout, and test script 14.13. Where
sections 1 to 13 disagree with it, section 14 is the current build.

## 1. Built / not built

**Built.** Branch `aimbot` at `3585b1ee`, preset `x64-Release`, incremental build.

- Command (Git Bash): `PATH="$HOME/.cargo/bin:$PATH" RUSTUP_TOOLCHAIN=nightly cmd //c "C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\build-aim.bat"`
- I ran it before every commit, so each commit builds on its own. Every run gave `BUILD OK`, exit 0 and zero
  `warning C` lines.
- DLL: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\_build\x64-Release\Mods\AimAssist\AimAssist.dll`.
  - It imports only `ZHMModSDK.dll` and `kernel32.dll` (`dumpbin /imports`).
  - No `user32`, and no input or hook API.
  - The kernel32 list includes `VirtualProtect`, but that comes from the static CRT: every other mod DLL in the same
    build imports it too, and nothing in `Src` calls it.
- The build relinks `ZHMModSDK.dll` as before. The SDK source is unchanged since `a3e3621f`, so the SDK DLLs in the
  game folder don't need replacing.
- **Not installed.** Install steps are in section 9.
- Files touched: only `Mods/AimAssist/Src/AimAssist.h` and `AimAssist.cpp` (`git diff --stat 1d783e49..3585b1ee`).
  No new file.

## 2. What I changed

Commit range for Agent 2: **`1d783e49..3585b1ee`** (`aimtest..aimbot`) in
`C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`. That's 12 commits, all signed (`G`), with no trailers.

| Commit | What |
|---|---|
| `84e2c96c` | Refactor, no behaviour change: shared look output with an owner tag (nudge or aimbot), generic trace buffer, scene-clear flag taken once per frame |
| `bf6e6f18` | F4: names cut at 47 bytes are never matched or given a slot |
| `b09d0108` | F3: shared aim-key edge; "was held" isn't updated while the SDK panel has focus |
| `c842b014` | F5: delta lifetime = 1.5 measured game frames (3 to 50 ms); lifetime in the dumps |
| `1b346c83` | F1 + F2: shared calibration (3 drift frames, 2 deg pulse stop, gain from the input the game actually took, drift-scaled threshold); loop output capped at 0.5 deg a frame |
| `e24e0613` | F2 tracking stop (30-frame turn ratio) in the shared loop; F1: u_ref not sampled while right mouse is held |
| `964b029a` | One shared actor pass for the ESP and the aimbot (ESP output unchanged) |
| `06246455` | The aimbot press: settle, lock, cached gain or calibration, tracking with dead zone and stops. Not reachable yet (no window) |
| `6c352c70` | AIMBOT window, sliders, live status, dump, cyan "x" on the locked head. Nudge and aimbot untick each other |
| `ed7e729e` | Panic key End (`tap(kb,end)` in the same `AddBindings` string); F7 read-only `eIAKBMAim` line |
| `ae2a9c04` | "Aim at" combo (Everyone only, other two greyed "not available"); opt-in read-only actor-type check line |
| `3585b1ee` | Cutscene backstop: camera far from 47, camera jump, camera entity changes counted |

### Design

**Shared code** (used by both the nudge test and the aimbot, not copied). Line numbers are in `AimAssist.cpp` at
`3585b1ee`.

- Look output channel: `PublishLookOutput` (2557), `ClearLookOutput` (2577), `FindLookDelta` (1731),
  `IsLookOwnerEnabled` (1768).
  - Each publish stores the owner, then the deltas, then the stamp.
  - The detour adds a delta only if all of these hold:
    - the owner's toggle is on;
    - right mouse reads held;
    - the SDK UI isn't focused;
    - the stamp is younger than the lifetime (F5);
    - the name is one of the two chosen slots.
  - The detour now also sums what it actually returned per axis (`m_LookConsumedHorizontal/Vertical`). The game
    thread takes that once per frame (`TakeLookFrame`, 1761) together with the user's own raw input.
- Calibration: `StepCalibrationRun` (541). Per axis, yaw then pitch:
  1. 3 zero frames to measure drift.
  2. Up to 6 frames of 0.5 u_ref, ended early once the axis has turned 2 deg.
  3. 3 zero frames.
  4. `g = (turn − drift × frames) / input consumed`.
  - "Not consumed" unless |corrected turn| ≥ max(0.05, 3 × |drift| × 9) and g is finite and non-zero.
- Control law: `ComputeLookOutput` (615). u = clamp(k·e/g, ±min(u_ref, 0.5 / |g|)).
- Progress check: `BeginProgressWindow` / `StepProgressWindow` (628, 640). It compares the camera turn over 30
  output frames with Σ g × consumed input, as ratio = actual·expected / |expected|².
  - It's skipped when |expected| < 0.5 deg or the user's mouse moved.
  - Input reported on frame m is counted toward the pose on frame m+1 (the measured latency).
- Settle check `StepSettleCheck` (866), immediate stops `FindStopReason` (876), aim-key edge `ReadAimKeyEdge` (2020),
  camera pose `ReadCameraPose` (419; it now also carries the camera entity's address as a number), angle math,
  `DescribeCalibration`, `LogTrace`.
- Actor pass: `CollectActors` (955). One bounded pass over `m_activatedActors` keeps alive, finite actors within a
  range of 47.
  - It skips 47's own entity and records why when it can't run (no player, no camera, no actor manager, size out of
    range).
  - The ESP takes its range out of the same frame, in the same order (`UpdateEspFrame`, 1497).
  - The aimbot runs its own pass only on the lock frame, so it works with the ESP off.

**Per game frame** (`OnFrameUpdate`, 1427), in order:

1. Frame timing and the lifetime (F5).
2. Scene-clear flag, UI focus, aim-key edge (F3), look frame.
3. Look-input harvest.
4. Nudge.
5. Panic key.
6. Game-aim cross-check (F7).
7. Aimbot.
8. Actor-type check.
9. ESP.
10. Probe.

**One aimbot press** (`UpdateAimbot`, 2707):

1. **Press.** This needs a new press, with the toggle ticked on an earlier frame and no UI focus. `StartAimbot` makes
   the nudge test's checks: both names, two different names, u_ref, camera, player. It reads the four sliders once.
2. **Settling.** Same rule as the nudge test: under 0.05 deg per frame for 5 frames, or 0.5 s.
3. **Lock** (`LockTarget`, 2869). A fresh actor pass, then `ChooseTarget` (695):
   - The candidate must be 1.5 m to the range from 47, its head at least 1.5 m farther from the camera than 47's own
     head, and its head inside the FOV half-angle.
   - Smallest angle wins. Within 0.1 deg is a tie, and the nearer actor wins.
   - No candidate: "no target".
   - The target is kept as its ZActor address **as a number**, never dereferenced from the stored value.
4. **Gain.** It uses the cached gain if it exists and was measured for the same two look-name slots. Otherwise it
   calibrates (shared code). The result is cached unless the user's mouse moved during the pulses.
5. **Tracking** (`StepTracking`, 3097). It runs every frame while held, with no "done" stop:
   - the shared control law with k = Strength;
   - the dead zone;
   - the turned-away growth stop;
   - the progress check.
6. **Every frame after the lock:**
   - `CheckCamera` (2923);
   - `UpdateLockedTarget` (2984), which finds the target again by comparing each live entry's address with the
     stored number, then checks alive, distance and angle;
   - the total-turn check.

**Gain cache** (`m_GainCache`, game thread only). It is dropped on:

- a scene clear (spec);
- the growth stop (spec);
- a tracking "not consumed" stop;
- a "gain no longer fits" stop.

It isn't used if the look-name slots changed. The window and the dump show it, with a note saying why it is or
isn't there.

### Which review fixes apply to the nudge test too

All the shared machinery is the nudge test's own, so F1 to F5 change the nudge test as well. This is deliberate,
since the fixes came from its review.

| Fix | Nudge test | Aimbot | Visible change to the nudge test |
|---|---|---|---|
| F1 | yes | yes | Pulses stop at 2 deg (4 frames at L=2 instead of 6), g from consumed input. Loop output is at most 0.5 deg a frame (about 7.75 units at g = −0.0645), where before it could reach u_ref × g ≈ 1.9 deg, so large errors close more slowly. u_ref isn't sampled while right mouse is held. |
| F2 | yes | yes | 3 drift frames before each pulse (calibration 20 frames at L=2 instead of 18), threshold scales with drift, drift in the window and dump. The 30-frame "not consumed" stop is in the nudge loop too, but a nudge rarely runs 30 loop frames. |
| F3 | yes | yes | Closing the panel while still holding right mouse no longer starts a nudge. |
| F4 | yes | yes | None in practice (no name that long was seen). |
| F5 | yes | yes | Delta lifetime about 9 ms at 165 fps instead of 50 ms. Dump shows the lifetime. |
| F6 | notes | notes | Kept in the test script (step 13). |
| F7 | no | yes | AIMBOT window only. The nudge window is unchanged. |

Two more shared changes. Both are invisible in normal use, but they belong in this list:

- The detour also needs right mouse "held" as last read by the game thread. Output was only ever published while
  held, so this changes nothing in practice.
- Ticking "Nudge test" unticks "Aimbot", and the other way round, because they share one output.

## 3. Conventions, math and the scratch model

Conventions are as in the nudge test: metres, world Z up, forward = −ZAxis/|ZAxis|, right = XAxis, yaw =
atan2(F.y, F.x), pitch = asin(F.z). Errors are wrapped with `remainder(a, 360)`. Angle between two vectors =
atan2(|a×b|, a·b).

- **Head:** `HeadPosition(foot, h)` (675) = foot + (0, 0, h), with h from the slider (1.2 to 1.9 m, default 1.65).
  This is the one swappable function. Standing NPCs only.
- **Loop:** e[n+1] = e[n] − k·ρ·e[n−D], with ρ ≈ 1 − b/d (b ≈ 4.1 m camera orbit, d = camera to head).
  - The measured latency is D = 1 (L = 2): stable for k·ρ < 1.0, no overshoot up to 0.25.
  - With D = 2 the limits are 0.614 and 0.149.
- **Why the "1.5 m farther from the camera than 47" rule:** a target closer to the camera than the pivot has
  ρ < 0, so the loop turns away from it.
  - The turned-away check can't see this case, because the camera does turn toward the target's direction.
  - This rule keeps ρ above about 0.27 for anything the lock accepts.
- **Dead zone** (deviation D2):
  - It enters when the miss at the target is under 3 cm and the error has stopped moving (under 0.02 deg since
    last frame).
  - It restarts above 6 cm.
  - Both bounds are capped at the spec's 0.2 and 0.4 deg, and apply to the larger of |yaw| and |pitch| error, as
    the spec words it.
  - In degrees that is 0.17 / 0.34 deg for a head 10 m from the camera and 0.034 / 0.069 deg at 50 m.

### Scratch model results (spec Verification step 1)

The scripts are in the session scratchpad and are not committed to either repo. Two of them are line-by-line Python
ports of the as-built logic:

- `asbuilt_model.py`: `StepTracking`, `ComputeLookOutput`, dead zone, turned-away check, progress window.
- `calib_port.py`: `StepCalibrationRun`.

The model setup:

- A 3D orbit camera: C = pivot − 4.1 m × F, pivot at 1.74 m, head at 1.65 m.
- Gains −0.0645 / −0.0582, u_ref 30.
- Pipeline: published on frame n, reported as consumed on n+1, seen in the pose on n+L.
- The target walks sideways at 1.5 m/s. The lock starts 6 deg off in yaw and 2 deg in pitch, with the gain cached.
- 4 s per run.
- "Miss" = distance at the target between the aim line and the head point, measured from 0.5 s on.

**Static target, k = 0.3 (default):**

| fps, distance | Inside the restart bound after (L=1 / 2 / 3) | Miss (L=1 / 2 / 3) | Dead-zone changes |
|---|---|---|---|
| 165, 10 m | 0.10 / 0.09 / 0.08 s | 1.6 / 0.7 / 1.7 cm | 1 entry in 4 s |
| 165, 50 m | 0.12 / 0.09 / 0.13 s | 2.7 / 0.2 / 0.4 cm | 1 entry in 4 s |
| 60, 10 m | 0.27 / 0.25 / 0.23 s | 1.6 / 0.7 / 1.7 cm | 1 entry in 4 s |
| 60, 50 m | 0.32 / 0.25 / 0.35 s | 2.7 / 0.2 / 0.4 cm | 1 entry in 4 s |

**Walking target, 1.5 m/s, k = 0.3:**

| fps, distance | Miss avg / max (L=1 / 2 / 3) | Dead-zone changes per s (L=1 / 2 / 3) |
|---|---|---|
| 165, 10 m | 4.0 / 4.3 cm, all three | 0 / 0 / 0.5 |
| 165, 50 m | 3.3 / 3.3, 3.3 / 3.3, 5.1 / 8.6 cm | 0 / 0.5 / 22.5 |
| 60, 10 m | 11.0 / 12.0, 10.9 / 11.8, 10.9 / 11.8 cm | 0 / 0 / 0 |
| 60, 50 m | 9.0 / 9.2, 9.0 / 9.0, 9.0 / 9.2 cm | 0 / 0 / 0 |

- **Static targets converge** in every case. **Walking targets settle to a steady lag** (the 60 fps rows never get
  inside the restart bound and hold 9 to 11 cm behind). No case shows a growth stop or a bad progress verdict.
- **The dead zone doesn't chatter at the measured latency** (L = 2): at most 0.5 changes per second.
  - At L = 3 and 50 m it toggles about 22 times a second, but inside a 3 to 9 cm band (under half a head).
  - A head is about 20 to 25 cm tall and 15 cm wide.
- **At 60 fps a walking target lags about 11 cm at 10 m** (P control, no prediction; spec "known gap").
  - That's near the edge of the head. Strength 0.45 gives 7.3 cm and 0.6 gives 5.4 cm.
- **A crossing NPC at 10 m hits the total-turn stop** (FOV + 20 = 35 deg at the defaults) after 3.7 s of holding.
  - This is by design (spec), and it is in the test script.

**Strength:**

- k = 1 rings at L = 2, so the slider tops out at 0.6, as the spec allows.
- At 165 fps, k = 0.45 or 0.6 on a walking target gives 20 to 32 dead-zone changes per second (max miss 7 to 10 cm).
- At 60 fps, 50 m and L = 3, k = 0.6 rings (max miss 51 cm).
- **Recommendation:** keep the default 0.3. Go to 0.45 only at low frame rates.

**Bad gain:**

- *Corrected after the Agent 2 review (it was only partly true):* a cached gain 3× too small or too large triggered
  "gain no longer fits" after 0.18 s (ratios 3.0 / 0.33) **only with a large error at the lock** (5 deg here). With
  the head near the crosshair the first 30 frames expect under 0.5 deg of turn, so no verdict is given: 3× too small
  is damped and never checked, and 4× too small (or 2× at strength 0.6) shakes ±0.9 to 1.8 deg at 30 to 50 m with no
  stop. Fixed in A1 (section 12).
- A wrong sign trips the turned-away stop after 0.04 s.

**Calibration** (`calib_port.py`):

- g comes out exact (−0.06450 / −0.05820) at L = 1, 2, 3 and 4, with or without drift of ±0.04 deg a frame.
- The 2 deg stop ends the pulse after 3 / 4 / 5 frames at L = 1 / 2 / 3, so each axis turns 2.9 / 3.9 / 4.8 deg (spec
  estimate: about 6).
- The whole calibration takes 18 / 20 / 22 frames: 0.11 to 0.13 s at 165 fps, 0.30 to 0.37 s at 60 fps.
- An ignored input is caught ("not consumed"). One dropped frame still gives the exact g.
- **Limit:** if u_ref were 10× too large, the first pulse would still turn about 19 deg before the 2 deg stop can
  react (latency). Before g is known, nothing can bound a pulse in degrees.

## 4. Self-check

| Check | Result |
|---|---|
| Null checks | Detour: `th`, `th->m_szName`. Game thread: `GetCurrentCamera`, `GetLocalPlayer` and its spatial entity, `Globals::ActorManager`, each actor entry's interface pointer before `QueryInterface`/`IsAlive`, the outfit pointer (type check only, plus the plausibility test). *Corrected after the Agent 2 review:* `Digital` on our own aim and panic actions runs only after `AddBindings` returned true, but the read-only `eIAKBMAim` read (F7 line) has no such guard, and neither has the `eIAKBMShoot` read added in A2. Both read the game's own actions, which need no binding of ours. Since A7 the type check also asks `VirtualQuery` before each read. |
| Non-finite values | The camera and every actor position are checked finite. Every range, angle, distance and ratio test is written so NaN fails or stops (`!(x <= limit)`). Calibrated g must be finite and non-zero, and cached gains are always finite. Slider values: only finite values inside the range are stored (`DrawClampedSlider`, `AlwaysClamp`). A non-finite delta is never added. |
| Loop bounds | Actor loops: `size() ≤ capacity()` checked, then `< size()` (500 max). `ChooseTarget` also bounds by the frame's array. Name copy: 48 bytes read at most. Slots 64, u_ref ring 128, traces 512 rows each. Calibration at most 3 + 6 + 3 frames per axis. |
| No pointers across frames | None kept. The locked target and the camera entity are stored as `uintptr_t` and only compared with live values. The pointer used is always the live array's or `GetCurrentCamera`'s, in the same frame. `m_ActorFrame` holds values only. |
| No per-frame heap allocation (game thread, detour) | Fixed arrays (`ActorFrame` about 12 KB, two traces about 16 KB each). Strings are formatted only on the render thread and in the dumps. |
| Locking | Detour: atomics only. `m_AimbotMutex`: one short scope per game frame (status, cache copy, one trace row) plus one for the type check. Render thread: one for the window, one for the marker, one for the type line. No game call and no ImGui call while holding it. |
| Game-memory writes | Same as the nudge test: the return value of `Analog` for the two chosen names, and `AddBindings` at engine start. The binding string now also carries `AimAssistPanicKey=tap(kb,end)` (one call, as before). `Digital` writes only our own `ZInputAction` members' `m_pkMap`/`m_iSeq` (aim key, panic key, `eIAKBMAim`, and since A2 `eIAKBMShoot`). |
| OS input | None. Grep for `SendInput`, `mouse_event`, `keybd_event`, `SetWindowsHook`, `RegisterRawInput`, `GetAsyncKeyState`, `GetKeyState`, `SetCursorPos` finds nothing, and there is no `user32` import. Keys are read only through the game's own input system. |
| Online | Nothing touches the network or online features. `Mods/Hitmen` not touched or built. |
| Off by default | `m_AimbotEnabled`, `m_NudgeEnabled`, `m_FindLookInputs`, `m_CheckActorType`, `m_EspEnabled` all start false and nothing is saved. With all off, the detour's first branch returns `Continue` after two atomic loads (stamp is 0). The panic key isn't read unless the aimbot is ticked, and `eIAKBMAim` isn't read unless the AIMBOT window is open. Since A2, `eIAKBMShoot` isn't read unless the aimbot is ticked, and since A6 neither is the render FOV. |
| Hook scope | Only the two chosen names change, only while the owner's toggle is on, right mouse is held, the UI isn't focused and a fresh delta was published. The aimbot publishes only after the lock (calibrating or tracking). |
| Behaviour kept | Probe window and markers untouched. Box ESP: same defaults, drawing, range test and order (it now skips 47's own entity, if it is ever in the array). NaN-safe comparisons, loop bounds from real array sizes. Nudge test: as listed in section 2. |

## 5. How each stop is implemented

After any stop, `ClearLookOutput()` has run (deltas 0, then stamp 0). A detour call that starts after it adds
exactly 0. The detour also stops adding on its own when:

- the toggle goes off;
- the UI takes focus;
- right mouse reads released;
- the stamp is older than about 1.5 frames.

Every stop sets "stopped: reason" (and a detail) in the window and the dump.

| Stop | Where | How |
|---|---|---|
| Right mouse released | `FindStopReason`, then the detour | `Digital` on our action reads false. The detour's held gate closes on the same game frame. |
| Toggle off | Detour + `UpdateAimbot` | The detour checks the owner's toggle on every call. The game thread stops the press next frame ("Aimbot unticked"). |
| Panic key (End) | `HandlePanicKey` (1987) | Read every game frame while the aimbot is ticked. Unticks it, stops any press ("stopped: panic key (End)"), clears the output. |
| SDK UI focus | Detour + `FindStopReason` | As in the nudge test. Checked before the button. F3: closing the panel mid-hold isn't a new press. |
| Pause, menu, loading | Detour + `FindStopReason` | No game-thread updates, so the stamp ages out within about 1.5 frames (3 to 50 ms). A gap over 100 ms ends the press ("game updates paused"). |
| Scene clear | `OnClearScene` detour + `UpdateAimbot` | Output zeroed at once, flag taken on the next frame: the press stops and the cached gain is dropped. |
| No player | `StepAimbot` | `GetLocalPlayer` or its spatial entity missing or non-finite, every frame. |
| No usable camera | `StepAimbot` | `ReadCameraPose` fails (null, non-finite, zero axis, roll, pitch over 80), every frame, with the reason. |
| No target at the lock | `LockTarget` | "no target: no living NPC inside the FOV cone and range", or the actor pass's own reason. |
| Target died | `UpdateLockedTarget` | `IsAlive()` false on the live entry with the stored address. |
| Target vanished | `UpdateLockedTarget` | No live entry with that address, its spatial entity gone or non-finite, or it moved over 2 m in one frame. |
| Target left range | `UpdateLockedTarget` | Over the range from 47 ("out of range"), or under 1.5 m from 47 / not 1.5 m beyond 47 from the camera ("too close"). |
| Target outside 2× FOV | `UpdateLockedTarget` | Angle between forward and head over 2 × the FOV half-angle. |
| Total turn over FOV + 20 | `StepAimbot` | Angle between the forward at the lock and now, every frame after the lock (pulses included). |
| Growth (6 frames) | `StepTracking` | The camera moved against last frame's error (by over 0.01 deg along it) on 6 frames in a row. Counted only while output went out in the last 3 frames, the error was above the restart bound and the user's mouse was still. Drops the cached gain. |
| Calibration pulse not consumed | `StepAimbotCalibration` | Shared calibration threshold (F2). |
| Not consumed while tracking | `StepTracking` | 30-frame ratio under 0.1. Drops the cached gain. |
| Gain no longer fits | `StepTracking` | 30-frame ratio under 0.4 or over 2.5. Drops the cached gain. |
| Camera far from 47 | `CheckCamera` | Camera over 10 m from 47's head point, every frame of a press (settling included). |
| Camera jumped | `CheckCamera` | After the lock: the camera moved over 1 m in one frame, or (once g is known) its forward turned by more than max(5 deg, 3 × the turn this frame's and last frame's input explain). |
| Plugin unload | SDK + destructor | As in the nudge test (detours removed under the hook lock, output zeroed). Still: don't unload mid-session (F6). |

## 6. Deviations from the spec, and why

| # | Spec | Built | Why |
|---|---|---|---|
| D1 | Strength 0.05 to 1.0, top 0.6 unless k = 1 is shown safe | 0.05 to 0.6, default 0.3 | Model: k = 1 rings at the measured latency (section 3). |
| D2 | Dead zone: stop under 0.2 deg, restart over 0.4 deg | 3 cm / 6 cm at the target, capped at 0.2 / 0.4 deg, and entering needs the error to have stopped moving (under 0.02 deg a frame) | 0.2 deg is 17 cm at 50 m, most of a head. In the model the plain degree zone was often entered halfway through an overshoot (30 cm static miss at 50 m) and switched 15 to 21 times a second on walking targets at 10 m. The built zone gives 0.2 to 2.7 cm static misses and at most 0.5 changes per second at L = 2. |
| D3 | Growth stop: error grows 6 frames in a row | Camera turned away from the target 6 frames in a row, only while sending, outside the dead zone, with the user's mouse still | A walking target makes the error grow while the loop is doing the right thing, so the spec's rule would stop presses and throw away a good gain. "Turned away" catches a wrong sign (0.04 s in the model) and never fired in the normal sweeps. |
| D4 | F2 tracking stop: "error shrank under 10% in 30 loop frames" | 30-frame ratio of actual camera turn to Σ g × consumed input. Under 0.1: "not consumed". Under 0.4 or over 2.5: "gain no longer fits". Both stop and drop the cache. Skipped under 0.5 deg expected or when the user moved the mouse. | A tracked error doesn't shrink once it's on the head (and a walking one can't), so "shrank" would misfire. The ratio tests the input-to-camera link directly. It also gives the stale-gain check the spec wanted ("risk: sensitivity or camera-mode change"). |
| D5 | Gain cached; re-measured on a new scene or a growth stop | Also dropped on "not consumed" and "gain no longer fits", not used if the look-name slots changed, and not kept if the user's mouse moved during the pulses | Each of these means the cached number may be wrong. The window and dump say which. |
| D6 | Candidate distance 1.5 m to range | 1.5 m to range from 47 (feet, like the ESP), **and** the head at least 1.5 m farther from the camera than 47's head | Spec doesn't say from what. The second rule keeps targets between the camera and 47 out (ρ < 0, section 3). The same rules apply during tracking ("too close"). |
| D7 | Ties: nearer one | Angles within 0.1 deg count as a tie | Exact float ties never happen. 0.1 deg is about 2 cm at 10 m. |
| D8 | "Total turn in one press over FOV + 20" | Counted from the lock, pulses included | The aim-in move before the lock is the game's own (same reasoning as the nudge test's D8). |
| D9 | Target "vanishes" | Not in the actor list, spatial entity gone, or moved over 2 m in one frame | The 2 m step guards against the stored address being reused by a different actor. |
| D10 | Stops listed | Added: camera far from 47 (10 m), camera jumped (1 m, or forward beyond what input explains), "too close" | Cutscene backstop (section 6b) and the ρ < 0 case. |
| D11 | Delta with 50 ms expiry | Lifetime 1.5 measured frames, 3 to 50 ms (F5); a frame gap over 100 ms still ends the press | Review F5. |
| D12 | (Constraint) output only while held | The detour itself also checks "held" | Makes the constraint hold inside the hook, not only in the game thread. |
| D13 | One window "AIMBOT" | It also holds the look-input finder and the two name pickers (collapsed), so the aimbot can be set up without the nudge window | The aimbot needs names and u_ref. Same code as the nudge window. |
| D14 | Status and dump fields | More than listed: candidates in the cone, camera distance, gain source and cache note, calibration with drift, dead-zone frames and changes, time to first "on the head", largest error after it, progress ratio, camera-to-47 distance, camera entity changes, calls per frame, delta lifetime, user input, a trace of up to 512 frames | So one dump answers most in-game questions. |
| D15 | Pulses turn "about 6 deg" | 2.9 to 4.8 deg per axis (F1 stop at 2 deg) | Review F1. |
| D16 | (Spec) knocked-out NPCs skipped only if the check is reliable | Not skipped. `IsPacified` (IActor slot 12) is not used | Not proven on this install. Knocked-out NPCs are valid targets (gap). Dead ones are skipped by `IsAlive`. |
| D17 | "Aim at": Everyone / Hostiles only / Civilians only | Everyone only; the other two greyed out "(not available)" | No confirmed read (section 6a). |
| D18 | Panic key through the binding system | Same `AddBindings` call as right mouse; read only while the aimbot is ticked | With the aimbot off, End does nothing. One binding block, one call. |

### 6a. Target filter: research, confidence, decision

Candidate reads found in source:

- **`ZActor::m_rOutfit` → `ZGlobalOutfitKit::m_eActorType`.** `ZActor.h:223` (`m_rOutfit`, 0xFF8) and
  `ZOutfit.h:66` (`m_eActorType`, 0x108). `EActorType` (`Enums.h:1884`) is: 0 civilian, 1 guard, 2 hitman.
  - Used upstream by the Editor's actor filter (`Mods/Editor/Src/Components/Actors.cpp:104-117`, the same
    null-check-only read) and by the Randomizer (`Randomizer.cpp:1446`, `:2955`).
  - `ZActor.h` was updated upstream for 3.280.0.0 (`532bce77`), 3.290.1.0 (`cc5760c8`) and again on 2026-11-16
    (`04e53a1e`), so the `ZActor` side (0xFF8) is maintained.
  - `ZOutfit.h` has only had formatting commits since 2022, so 0x108 is either still right or was never rechecked.
- **`ZActor::m_bContractTarget`** (bit at 0x117A, `ZActor.h:252`) for "targets". The Editor uses it too
  (`Actors.cpp:147`).
- **`ZActor::m_eActorGroup`** (0x4A8): the enum is only `eAG_Group_A` to `D` (`Enums.h:1354`). That says nothing
  about hostile or civilian, so I rejected it.

Confidence: **medium.**

- In favour: it's the SDK's own declared layout, two upstream mods use it, and it's been maintained.
- Against: it has never run on this install (3.300.1.0), it's a pointer chase into another entity, and "guard" in
  the outfit kit may not match "hostile" (a disguised 47 or an enforcer).

The prompt's stop rule and the spec say to use it only if it reads cleanly on a live actor. I can't check that
without the game, so:

- The filter ships as **Everyone only**, with the other two greyed out "(not available)".
- Nothing about targeting reads the type.
- There's an opt-in, read-only line in the AIMBOT window: "Check actor type read (unconfirmed, read-only)", off by
  default.
  - While ticked and the window is open, it shows the type number and name and the contract-target bit of the actor
    the aimbot would pick right now.
  - It's also in the dump.
  - It reads the outfit pointer only if it looks plausible: non-null, 8-aligned, inside the user address range.
    That isn't a guarantee.
- The spec allowed an extra read-only line in the probe window, but the probe window must not change, so it lives in
  the AIMBOT window instead.

If the line reads guard on guards and civilian on civilians in the test (step 12), the next build can enable the two
filter entries.

### 6b. Cutscene / not under player control: research and gap

**No reliable read found.** What I looked at:

- `ZHM5CrippleBox.h:14-16`: `m_bInSequence`, `m_bSequenceAllowCamera`. These are per cripple-box entity. The SDK
  has no global for the active one, only `Functions::ZHM5CrippleBox_UpdateFlags` (`Functions.cpp:478`). Using it
  would mean a new hook or an entity search, with unconfirmed meaning.
- `ZHitman5.h` (fields from 0x720 on, `m_pInput` at line 404): nothing that says "player has control".
- `ZCameraEntity.h`, `ZHM5InputManager.h`, the FreeCam camera switching (`FreeCam.cpp:600-640`): no flag that
  tells the player camera from a cutscene camera without an unconfirmed offset.

This is a **gap**. The backstops, all offset-free:

- The press needs right mouse held, and the game turns off our input with its own input manager in menus. Whether
  it does so in cutscenes is unknown.
- Camera over 10 m from 47: stop (also blocks a lock).
- Camera moved over 1 m in one frame, or its forward turned by more than max(5 deg, 3 × what the input explains):
  stop. That's a cut.
- Look input not consumed (calibration, or the 30-frame ratio under 0.1): stop. A cutscene camera that ignores look
  input ends up here within 30 frames.
- Total turn over FOV + 20, and target outside 2× FOV.
- Camera entity address changes after the lock are counted (window and dump) but don't stop anything. Unknown
  whether the address changes at a cut.

Worst case: a cutscene that keeps the player camera, takes look input and stays near 47. There the aimbot would keep
turning until one of the stops above fires, or right mouse is released.

## 7. Cost per frame

Estimates from the code, not measured.

- **Everything off** (the default):
  - Detour: two atomic loads, then `Continue` (unchanged).
  - Game thread, on top of the nudge test's cost:
    - the frame-time average and lifetime store;
    - three atomic exchanges (look frame);
    - a few atomic loads (panic, game aim, type check);
    - two short mutex scopes copying about 600 bytes (aimbot status) and a small struct (type check).
  - No `Digital` call. No actor pass unless the ESP is on.
- **Aimbot ticked, not pressed:** `Digital` twice (aim key, panic key), plus once more while the window is open
  (`eIAKBMAim`).
- **Lock frame (once per press):** one actor pass. For each of up to 500 entries that's a `QueryInterface`, a
  distance and an `IsAlive` within range, then a scoring loop with one `atan2` per in-range actor. Probably tens of
  microseconds.
- **Each tracking frame:**
  - one camera read;
  - `GetLocalPlayer` and its `QueryInterface`;
  - up to 500 pointer compares to find the target, then one `QueryInterface` and one `IsAlive`;
  - about 20 trig calls;
  - one trace row under the lock.
  - A few to a few tens of microseconds.
- **Detour while publishing:** as in the nudge test, plus one atomic load (held) and one atomic add when it adds.
- **Type check ticked (window open):** one actor pass every frame, plus one more scan to find the chosen actor.

## 8. Assumptions still unverified

| Assumption | What I rely on | How the test exposes it |
|---|---|---|
| `tap(kb,end)` fires once per End press, and adding it to our block doesn't break the right-mouse action | FreeCam's `tap(kb,f9)` pattern. `end` found in the exe's key-name table | Step 0 (right mouse still works), step 7 (End stops it) |
| `eIAKBMAim` through `Digital` reads true while 47 aims | Clumsy reads `eIAKBMCover` the same way | Step 2: the cross-check line follows right mouse |
| `IsAlive()` goes false as soon as an NPC dies, and corpses are never picked | IActor slot 11, as the ESP uses | Steps 6 and 11 |
| Knocked-out NPCs stay `IsAlive()` and are valid targets | Not checked | Step 11 |
| The ZActor address of a live actor doesn't change and isn't reused within a press | Actors are pooled entities | A sudden "target gone" while it is plainly there |
| 47 is not in `m_activatedActors` | ESP experience (no box on 47) | 47 is skipped anyway |
| Standing NPC head ≈ foot + 1.65 m | The probe dump and spec | "x" on the head (step 4), slider (step 10) |
| Camera orbit radius about 4.1 m (aim-in camera closer) | Probe dump | The "1.5 m beyond 47" rule rejecting a reachable NPC right next to 47 |
| Latency: published on n, seen on n+2 | Nudge trace | Progress check firing "gain no longer fits" with a fresh gain |
| *Since A5:* the game reads each look name once per frame, and the first read after a publish is the camera's | Each publish is now added at most once per axis (no 1.5-frame lifetime any more; 50 ms age cap for pauses). The nudge log of 2026-12-16 measured 1 call per frame on both names. If the game read a name twice per frame, only the first read would get the delta, and the user's input would be counted twice in the A3 sums. | "Calls per frame" in either dump is the share of our output frames the game took: about 1.0 expected. Clearly under 1.0 means two of our updates came between two of its reads, so a delta was overwritten. |
| Camera turns only from look input while aiming (no game smoothing or assist) | Nudge result (no overshoot) | "gain no longer fits" or "camera jumped" with hands off |
| The aim-in camera stays within 10 m of 47 | Probe distances | "camera far from 47" in normal play |
| The outfit actor-type read | Section 6a | Step 12 (opt-in only) |

## 9. Install steps for the user

Not done. I don't touch the game folder unless you say so. Only the mod DLL changed, so the SDK DLLs in the game
folder stay as they are (same SDK source).

1. Close the game.
2. Back up `C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail\mods\AimAssist.dll` (copy it somewhere).
3. Copy `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\_build\x64-Release\Mods\AimAssist\AimAssist.dll` over it.
4. Start the game offline as before.

This DLL contains the probe, the box ESP, the nudge test and the aimbot. Everything is off by default.

## 10. Untested

- Nothing has run in the game. "Built" means it compiles and links with no warnings, and the loop logic matches the
  scratch model.
- Everything in section 8.
- The target-type read (opt-in line only) and any cutscene behaviour.
- Controller input (spec: mouse only).
- Frame rates under about 30 fps: the model only covered 60 and 165.
- Mod unload or reload mid-session (F6). Our binding block, which now has two actions, stays in the game's action
  map after an unload.
- Scoped weapons, cover, ladders, crowds of 50+ NPCs in the cone.
- The first-press calibration jerk with a real target: 3 to 5 deg per axis, then the turn back.
- The once-per-publish delta (A5, section 8). It changes the proven nudge path too. Steps 2b, 4 and 4c check "calls
  per frame".

**Least sure about:** the 30-frame progress check while tracking (D4).

- It's new logic and the only evidence for it is the model.
- It assumes the camera turns only from look input, with the measured one-frame step from "consumed" to "seen".
- In-game camera smoothing, camera collision near walls, or a game aim-assist could push the ratio outside 0.4 to
  2.5 with a correct gain.
- That would give false "gain no longer fits" stops. Each one also drops the cache, so the next press calibrates
  again (a jerk).
- If that shows up in the test, the dump shows the ratio. The fix would be to widen the band or make gain-off only
  drop the cache without stopping.
- Close second (as of `3585b1ee`): the F5 lifetime. Replaced in A5. For the fixed build, see section 12.

## 11. In-game test script

For the hard-lock build, also run section 13.10 (after steps 0, 1 and 2b here). Where this script describes the lock
timing, the twitch or the Strength range, 13.10 is current.

Offline, Paris, practice on non-hostile NPCs, mouse (not controller). Spec Verification step 3 plus Agent 2's
additions from the nudge review, adjusted to what was built.

The game gets no mouse input while the SDK panel has focus. Every "move the mouse" or "hold right mouse" step starts
with the panel closed (Insert). Keep the SDK UI visible (don't press F11), or the "x" won't be drawn.

0. **Nothing ticked, panel closed:** draw the pistol, hold right mouse and fire once. 47 must aim and shoot as
   usual. Press End: nothing happens (End is only read while the aimbot is ticked). If 47 doesn't aim, quit and
   restore the backed-up DLL.
1. Press Insert, click **AIMBOT**, open **Look inputs**, tick **Find look inputs**, close the panel.
   - Move the mouse slowly left and right for 3 s, then up and down for 3 s. Don't hold right mouse while doing it:
     u_ref isn't sampled while it's held.
   - Note the frame rate before and after ticking Find look inputs.
   - Press Insert: both names are picked (`eIAKBMLookHorizontal` / `eIAKBMLookVertical`) and u_ref shows a number
     (about 30 last time). Untick **Find look inputs**.
2. Close the panel and hold right mouse. Both "Aim key (right mouse) held" and "Game's own aim (eIAKBMAim,
   cross-check only) held" should say yes, and both say no when you let go.
   - 2a. **ESP unchanged:** open **BOX ESP**, tick it at the defaults, close the panel. Boxes and the N/M counts look
     as before. Untick it.
   - 2b. **Nudge test still works** (it shares the changed machinery): open **AIM NUDGE TEST**, tick **Nudge test**,
     close the panel, hold right mouse with your hand off the mouse. Expect "stopped, done: both errors under 0.3
     deg", now with a short pause before each pulse (drift frames) and smaller pulses. Press **Dump nudge result to
     log** and check "calls per frame" is about 1.0. If the nudge fails here, the shared code is at fault, not the
     aimbot. Untick **Nudge test**. (The fixes for A1, A3 and A5 change code the nudge shares: the progress check and
     the detour.)
3. Tick **Aimbot** (the Nudge test gets unticked if it was on) and close the panel. Point at a wall with no NPC
   inside the cone. Hold right mouse: nothing turns, and the status says "stopped, no target: ...". Let go.
   - 3a. **Shooting untouched (A2).** Aimbot still ticked, panel closed, right mouse not held: click 5 times, slowly.
     Every click must fire as usual. Press Insert: the line "Game's shoot (eIAKBMShoot, read-only, for recoil)" shows
     "presses seen" 5 higher than before. If a click doesn't fire, untick Aimbot and report: the shoot read gets in
     the game's way. If the count doesn't move, the shoot read doesn't work on this install (recoil then gets no
     grace, so 4a will likely stop).
4. Stand 10 to 20 m from a standing NPC and put them near the crosshair (inside about 15 deg). Hold right mouse,
   hand off the mouse.
   - First press of the scene: after 47 aims in, the view twitches by a few degrees (the gain measurement), then
     turns to the head. The cyan "x" sits on the head, and the status reads "tracking, on the head".
   - Fire once: the shot goes where the "x" is.
   - Let go: the "x" disappears.
   - Press Insert, then **Dump aimbot result to log**. "Cached gain" should now say "measured this scene", and
     "calls per frame" should be about 1.0.
   - Since A6 the lock comes at least 0.3 s after the press (the settle waits for the camera's distance and the
     render FOV too), so the start is a little slower than before.

   For 4a to 5c (Agent 2's additions): let go of right mouse at once if the view shakes, and press **Dump aimbot
   result to log** afterwards.

   - 4a. **Fire while tracking (A2).** With the gain cached, hold on a standing NPC until it says "on the head". Fire
     3 shots, about 1 s apart, still holding. Note the status after each shot and whether the view kicks visibly. Dump
     right after. Expected now: no stop; the dump says "Shots seen: 3" and the trace marks those frames "shot". A stop
     after a shot ("camera turned away...", "gain no longer fits", "view shaking", "camera jumped") means the recoil
     outlasts the grace windows (0.3 s for the per-frame checks, 1 s for the progress check). Report the dump with
     the trace.
   - 4b. **Hand on the mouse (A3).** Repeat step 4 with your hand resting on the mouse as in normal play. Expected
     now: it tracks as before, with no stop. "Your mouse input while it ran: tracking" may be above 0; that is
     accounted for now. A stop with only a resting hand: report the dump.
   - 4c. **Frame limiter (A5).** Do step 4 once uncapped and once with the frame rate capped at 60. Both dumps should
     show "calls per frame" about 1.0. Clearly under 1.0 in either: report both dumps (section 8).
   - 4d. **Gain drift (A6).** In the first dump of a scene, note "last turn ratio" (the first window is 10 frames,
     then 30). The nudge trace suggests about 0.8 to 0.9 if the gain is still drifting at the lock; the longer settle
     should bring it closer to 1.0. The trace now has "camera to 47" and "render FOV" columns: note whether either
     still moves after the lock.
5. Press again on another NPC: no twitch this time ("Gain used ... (cached)").
   - 5a. **Small FOV (A4).** Load a new scene. Set the FOV to 2 deg and press on an NPC right at the crosshair.
     Expected now: the twitch, then tracking, with no "stopped: target left the cone". Set it back to 15.
   - 5b. **Modes (A1).** Finger ready to let go. Get the gain cached with the pistol, then press with the
     precision-aim key held, or with a scoped rifle, on an NPC 30 m or more away. Expected: if the render FOV changed
     by over 10%, the cache is dropped ("dropped: render FOV changed ...") and it measures again (twitch). If the FOV
     didn't change but the gain did, it stops within about 0.1 to 0.3 s ("view shaking around the head" or "gain no
     longer fits"), and the next press measures again. No shake that goes on. Then go back to the pistol and press
     again. Note the stop reason, the ratio, "most error sign changes" and the render FOV in each dump.
   - 5c. **Options (A1).** Pause, change mouse sensitivity in the options, resume and press. From the model, at
     Strength 0.3: a change to under about half or over about 2.5× stops with "gain no longer fits" (or "view
     shaking") and the next press measures again; a smaller change only turns slower or faster, with no shake. Note
     the ratio. Same for invert Y: expect "camera turned away from the target", then a new measurement.
6. Two NPCs in the cone: the one nearer the crosshair is picked. Let go and press again: it picks again (aim
   differently to see it switch).
7. Hold on a walking NPC: the view stays on them.
   - Crossing someone at about 10 m stops after about 3.5 s with "stopped: total turn over FOV + 20 deg". That's by
     design (spec); a wider FOV raises the limit.
   - Kill the locked NPC mid-hold: it stops ("stopped: target died") and doesn't jump to another.
   - Hold again, then press End mid-turn: it stops ("stopped: panic key (End)") and Aimbot is unticked. Tick it
     again.
8. Hold right mouse and press Esc mid-turn. Nothing turns in the pause menu. After you resume, the status reads
   "stopped: game updates paused ..." and nothing turns until a new press.
9. Hold right mouse and press Insert mid-turn: it stops ("SDK UI has focus"). Close the panel while still holding:
   nothing starts until you let go and press again (F3). Then Alt-Tab mid-turn and come back: nothing turns until a
   new press.
   - 9a. **Panel release (F3 note).** Hold right mouse, press Insert, let go while the panel is open, close it, press
     right mouse once. Expected (unchanged): nothing starts until a second press.
10. Move the **Head height** slider, close the panel and press again: the "x" moves up or down with it.
11. Seated and crouching NPCs: note where the "x" sits (above or beside the head is expected). Point at a corpse or a
    knocked-out NPC: note whether either is picked. Corpses shouldn't be. Knocked-out NPCs probably are.
12. Optional: tick **Check actor type read (unconfirmed, read-only)**. Put a guard, a civilian and the mission target
    near the crosshair in turn, and note what the "Would pick" line says for each. Untick it.
    - 12a. **Only after a save (A7).** The read now checks its bytes with `VirtualQuery` first and says "not
      readable, nothing read" if they aren't, but the offsets are still unconfirmed, and a page freed between the
      check and the read could still crash the game.
13. Press **Dump look inputs to log** and **Dump aimbot result to log**. Quit to the main menu and load another
    mission: no crash, and nothing turns by itself. The first press there twitches again (cache dropped: "new
    scene"). Paste the `[AimAssist]` lines to Agent 0. The log is `HITMAN 3\ZHMModLoader.log` (game root, not
    `Retail`) and is wiped at every launch, so copy it before relaunching. **Don't unload or reload AimAssist from
    the SDK mod menu at any point** (F6).
14. If a cutscene starts while you're holding right mouse: note the stop reason it shows, if any. Loading screens:
    nothing turns.

| What you see | What it means |
|---|---|
| Log says "key bindings (hold right mouse, tap End for panic): failed", or the window says the binding failed | `AddBindings` rejected the block. The string changed from the one tested in-game (End was added), and both the nudge test and the aimbot need it. Report. |
| 47 doesn't aim with right mouse, even with everything off | Our binding block (now with End) takes the button. Restore the DLL and report. |
| "Calls per frame" clearly under 1.0 in a dump | Since A5, the game skipped some of our output frames (two of our updates between two of its reads), so some deltas were overwritten (section 8). Report the dump. |
| "stopped: view shaking around the head" | The error changed sign 4 times in 16 frames (A1): the gain is too small for this camera (scope, precision aim, sensitivity), or Strength is too high for the frame lag. The cache is dropped and the next press measures again. If it repeats right after a fresh measurement, try Strength 0.2 and report the dump. |
| A click doesn't fire with Aimbot ticked | The `eIAKBMShoot` read (A2) gets in the game's way. Untick Aimbot and report. |
| "Shots seen" stays 0 while you fire | The shoot read doesn't work on this install. Recoil then gets no grace, and firing while tracking will likely stop the press. Report. |
| "Game's own aim" stays "no" while 47 aims | The F7 cross-check doesn't read on this install. Harmless (display only). Report. |
| End does nothing with Aimbot ticked | `tap(kb,end)` didn't bind. Report. Untick by hand instead. |
| "no target" with an NPC plainly near the crosshair | Check the FOV and range sliders. The NPC may be under 1.5 m from 47 or between the camera and 47. The dump shows the candidate count. |
| Twitch on every press | The cache keeps being dropped. The dump's "cache now" note says why. |
| "stopped: gain no longer fits" or "look input not consumed" while hands off | See section 10, least sure. Report the dump (ratio and trace). |
| "camera turned away from the target 6 frames in a row" | Wrong gain sign or size. Report the dump. |
| "camera jumped" or "camera far from 47" in normal play | The backstop thresholds are too tight for this camera. Report the dump. |
| Wobble around the head | Strength too high for the frame rate. Try 0.2 and report. Since A1, a wobble over about 0.25 deg each way stops the press within about 0.1 to 0.3 s ("view shaking"). |
| Stays a little behind a walking NPC | Expected at low fps (about 11 cm at 60 fps, no prediction). Strength 0.45 roughly halves it. |
| Keeps turning in a menu or after a pause | The delta didn't expire. Bug, report. |

**Pass:**

- Step 0 is normal, and in step 3a every click fires.
- Steps 2a and 2b behave as before.
- Steps 3 to 7 behave as described, including 4a (no stop after shots) and 5a (no cone stop at FOV 2).
- Steps 8 and 9 show no stray turning.
- Step 13 shows no crash.

## 12. After the Agent 2 review

Date: 2026-12-17. Review: `docs/reviews/aimbot.md` (verdict: fix A1 and A2, then OK). SDK branch `aimbot`, commits
`3585b1ee..d94a2038`, one or more per finding, local only: not pushed, not installed. Every commit built with
`BUILD OK` and zero `warning C`. Diff: `AimAssist.cpp` and `AimAssist.h`, +440 / −140. Nothing ran in the game.

| Commit | Finding | Change |
|---|---|---|
| `252891e8` | A1 | Shake stop (sign changes), first progress window 10 frames, upper ratio cap 0.9/Strength, no verdict on a back-and-forth window |
| `c256ad56` | A2 | Read the game's `eIAKBMShoot`; grace for recoil in the tracking checks; no cache from a calibration near a shot |
| `4c5f9002` | A5 | Each publish added at most once per axis instead of the 1.5-frame lifetime |
| `a02730b4` | A3 | The user's own signed input counted in the progress and turned-away checks instead of switching them off |
| `a12c1767` | A4 | Wider cone during the calibration and until tracking brings the head back |
| `01b5c5c6` | A6 | Aimbot settle also waits for camera distance and render FOV, and at least 0.3 s |
| `5aa2a2e1` | A1 (optional part) | Cached gain keyed on the render FOV (10% tolerance) |
| `c652e627` | A7 | `VirtualQuery` before every byte the opt-in type line reads |
| `476488f1` | A1 | Shake stop text also names Strength too high for the lag |
| `d94a2038` | A6 | Render FOV only read while the aimbot is ticked (it ran with everything off) |

Order of work: A1, A2, A5, A3, A4, A6, then A1's optional part, then A7. A5 came before A3 because A3's user-input sums
rely on A5's "add each publish once" detour.

### Per finding

**A1 (High): a cached gain too small shakes with no stop. Fixed.**

- **Shake stop:** per axis, the error's sign changes are counted over the last 16 frames, only while |error| is
  above the larger of the dead-zone restart and 0.25 deg. A frame isn't counted when:
  - nothing was sent in the last 3 frames;
  - the user's input led (A3);
  - it is within 0.3 s of a shot (A2).
- Four sign changes stop the press with "stopped: view shaking around the head" and drop the cache.
- **Faster check:** the first progress window after the lock is 10 frames (then 30 as before), so a stale cached gain
  gets its verdict at 0.061 s at 165 fps instead of 0.18 s.
- **Upper ratio:** the upper limit is min(2.5, 0.9 / Strength): 2.5 at the default 0.3, 1.5 at the top (0.6). A gain
  small enough to make the loop ring is "off" even under 2.5. A correct gain (ratio about 1) passes at any slider
  value.
- **Back-and-forth window:** a window whose net expected turn is under 30% of its path (ours plus the user's) gives
  no verdict, since the ratio means nothing there.
- **Optional part (`5aa2a2e1`):** the cache stores the render FOV it was measured at. A press at a FOV more than 10%
  away doesn't use it ("dropped: render FOV changed since it was measured (scope or precision aim?)") and measures
  again. If either FOV is unknown, the cache works as before.
- **Window and dump:** "last turn ratio" and "most error sign changes in 16 frames N (stop at 4)".
- **Tuning, model only:**
  - 4 changes in 12 frames missed the cycles at 3 frames of lag.
  - 16 frames with a 0.15 deg floor gave false stops at Strength 0.6 with 2 frames of lag.
  - 16 frames, 4 changes and a 0.25 deg floor was the first setting with neither.

**A2 (High, a guess): firing trips the stops. Handled as Agent 2 suggested. Unverified.**

- **The read:** `eIAKBMShoot` (`Enums.h:8823`, value 197, next to `eIAKBMAim` = 196) is read-only through
  `Digital` on our own `ZInputAction`, every frame while the aimbot is ticked. This is the pattern the F7 line uses
  for `eIAKBMAim`. No offset is involved.
- **0.3 s after the last frame it read held:**
  - the turned-away count is off;
  - the sign-change count is off;
  - the camera-jump forward check is off (the other camera checks stay).
- **1 s after a shot:** a progress window that touches it gives no verdict.
- **Calibration:** a calibration with a shot within 1 s of any of its frames isn't cached ("not kept: a shot's recoil
  may have moved the camera during the pulses").
- **Shown in:**
  - the window: "Game's shoot ... held: yes/no, presses seen N";
  - the status and the dump: "Shots seen";
  - the trace: a "shot" column.
- **Grace lengths:** both come from the model. With a recoil that recovers over up to 1 s, a shorter progress grace
  still stopped some runs.
- **Not verified:**
  - whether `Digital` reads `eIAKBMShoot` true on a click (step 3a counts the presses);
  - whether the extra `Digital` call changes the game's own shooting (step 3a);
  - the real recoil size and timing (step 4a).

**A5 (Medium): the delta lifetime drops or doubles deltas. Fixed as suggested (widened, then once per publish).**

- **Once per publish:**
  - Per axis, one 64-bit atomic holds the publish's sequence number (high half) and the delta's float bits (low
    half), so the detour always sees a matching pair.
  - The detour exchanges a "taken" sequence, so each publish is added at most once per axis, by the first call that
    reads it.
  - Clearing sets sequence 0.
- **Age cap:** a fixed 50 ms cap stays, for pause, menu and loading.
- **Removed:** the smoothed frame time and the 1.5-frame lifetime with its 3 to 50 ms bounds.
- **"Calls per frame":** now the share of our output frames the game took, at most 1.0.
- **Scope:** the nudge test shares the detour, so this applies to it too (step 2b).

**A3 (Medium): a hand on the mouse switches the checks off. Fixed.**

- **The detour:** sums the user's signed raw value per look name on every call while the output is live, including
  calls that add nothing since A5.
- **Progress window:**
  - the expected turn includes the user's input;
  - no verdict when the user's path is larger than ours;
  - the 30% back-and-forth guard counts both paths.
- **Turned away:** the user's turn (last frame's input × gain) is taken out of the camera's turn. The check, and the
  A1 sign-change count, skip a frame only when the user's part was larger than ours.
- **Scope:** the nudge test's progress check is the same function, so it now counts the hand as well, instead of
  skipping the window.

**A4 (Medium): small FOVs fail the first press. Fixed.**

- **Wide cone:** max(2 × FOV, FOV + 10 deg). It applies from the start of the calibration until tracking first brings
  the head inside 2 × FOV, and at most 0.5 s into tracking.
- **Total-turn cap:** unchanged.

**A6 (Low): the lock comes before the gain settles. Fixed, aimbot only.**

- **Settle:** five frames in a row with:
  - the forward under 0.05 deg a frame;
  - the camera-to-47 distance moving under 1 cm a frame;
  - the render FOV moving under 0.05 deg a frame.
- **Timing:** never before 0.3 s from the press, and 0.5 s still ends it.
- **Render FOV:** read on the render thread in `OnDraw3D` from `cameraViewToClip.m22`, as the probe reads it (40.0
  deg in the probe dump), then handed to the game thread. It is only read while the aimbot is ticked (`d94a2038`), and it
  goes stale while F11 hides the SDK UI.
- **Trace and dump:** the trace has "camera to 47" and "render FOV" columns; the status and the dump show the render
  FOV.
- **Nudge settle:** unchanged.

**A7 (Low): the actor-type read. Made bounds-safe as far as the source allows. The read stays.**

- **Gate:** it still runs only while the AIMBOT window is open and the box is ticked. `m_CheckActorType` starts false
  and isn't saved.
- **ZActor bytes:** before any read, `VirtualQuery` must show the range from `m_rOutfit` (0xFF8) to
  `m_nActorRuntimeId` (0x119C, `static_assert`ed in `ZActor.h`) as one committed, readable region with no guard or
  no-access page. That range covers the outfit pointer and the contract-target bit (0x117A).
- **Outfit:** after the pointer passes the old plausibility test, the outfit's `m_eActorType` (0x108, 4 bytes) must
  pass the same check.
- **Failure:** the line says "not readable, nothing read".
- **Not covered:**
  - a page freed by another thread between the check and the read can still fault;
  - the offsets themselves are still unconfirmed in-game, and the label stays.

### The two report claims Agent 2 found wrong

- **Section 4, "`Digital` only after `AddBindings` returned true":** corrected. It holds for our aim and panic
  actions, not for the `eIAKBMAim` read (and now `eIAKBMShoot`).
- **Section 3, "3× too small or too large gives 'gain no longer fits' after 0.18 s":** corrected. It needed a large
  error at the lock.

### Scratch model, final parameters

The scratch model is `fix_model.py`: the fixed press, ported onto the 3D orbit camera of `aimbot_model.py`, with
`calib_port.py` for the first press. It isn't in the repo. "As built" runs the `3585b1ee` logic in the same model.

**Shake, A1:**

| Case | As built (`3585b1ee`) | Fixed |
|---|---|---|
| Cached gain too small, 30 and 50 m: 4× at Strength 0.3 and 2× at 0.6, 2 and 3 frames of lag, lock error 1 or 5 deg, 165 and 60 fps (32 cases) | 20 shake with no stop, ±0.9 to 1.9 deg; 12 stop "off" at 0.18 s (165 fps) or 0.50 s (60 fps) | All 32 stop: 0.061 to 0.121 s at 165 fps, 0.167 to 0.333 s at 60 fps ("off" from the 10-frame window, or "view shaking") |
| 3× and 4× at Strength 0.3, 3 frames of lag, 10, 30 and 50 m, lock error 1 deg | 4 of 6 shake ±1.8 to 2.7 deg with no stop | All 6 stop "view shaking" at 0.109 to 0.115 s |
| 10 m, lock error 1 deg, Strength 0.3, 2 frames of lag, real/used gain from 0.3 to 4 | 0.3: "off" at 0.18 s. 0.5 to 4: no stop, swing ≤ 0.10 deg | 0.3: "off" at 0.061 s. 0.5 to 3: no stop, same swing. 4: "view shaking" at 0.079 s (it rang down and settled as built; the gain is 4× off, so the next press measures again) |

**Still target, right gain, A1:**

- Strength 0.3 at 1, 2 and 3 frames of lag, 5 to 50 m, 165 and 60 fps: no stop in either build. The mean miss is
  identical, 0.0 to 2.7 cm.
- Strength 0.05 to 0.6 at 2 and 3 frames of lag, 10 and 50 m: no stop.

**Walking target, 1.5 m/s across, right gain:**

- Same grid: identical in both builds.
- Mean miss: 3.3 to 5.1 cm at 165 fps, 9.0 to 14.1 cm at 60 fps.
- The only stops are the by-design total-turn stop at 5 m (1.9 s) and 10 m (3.7 s).

**Fire-recoil kick, A2:**

- The grid, 256 runs at Strength 0.3 with 2 frames of lag:
  - kicks of 0.5, 1.5, 3 and 6 deg up, with up to 0.3× sideways, spread over 3 frames;
  - recovery none, 0.15, 0.6 or 1 s;
  - 3 spaced shots or 4 fast ones;
  - 10 and 50 m, still and walking, 165 and 60 fps.
- Results:
  - as built: 187 stopped (114 "not consumed", 68 "off", 5 "turned away");
  - the fixed build with the grace switched off: 170;
  - fixed: 0.
- The recoil shape is a guess.

**Hand on the mouse, A3:**

- Right gain, Strength 0.3, 2 and 3 frames of lag, 10 and 30 m, still and walking, 3 hand levels × 5 seeds: no stop
  in either build, apart from the walking 10 m total-turn stop (10 of 40 in both).
- Strength 0.6 at 3 frames of lag with a hand on the mouse:
  - At 30 m, all 10 runs stop with "view shaking". As built they don't stop, but swing 0.5 to 1.2 deg and miss by 12
    to 26 cm (8 to 17 cm at Strength 0.3). The loop is past its margin there: 0.6 × 0.86 = 0.52, against about 0.45
    for 3 frames of lag. `476488f1` makes the stop text say so.
  - At 10 m: none.
- With a hand on the mouse, walking at 10 m:
  - a wrong gain sign stops with "turned away" at 0.042 s (as built: "left the cone" at 0.32 s);
  - a cached gain 3× too small or too large stops with "off" at 0.061 s (as built: no stop).

**Small FOV, A4:**

- FOV 2 deg, first press, 1 to 3 frames of lag, 10 and 50 m, 5 lock errors within 2 deg (30 runs).
- As built, 15 stop with "left the cone". Fixed: 0.

### Left open

- **Holding the trigger:** while the shoot action reads held every frame (an automatic held down), the turned-away,
  sign-change, progress and camera-jump checks stay off.
  - Still active: the cone, total turn, camera far from 47, panic, release, focus and pause stops.
  - A wrong gain then shakes until you let go of either button.
- **A2 depends on an unverified read:** if `eIAKBMShoot` doesn't read, firing behaves as built (the model stops most
  such runs, see above).
- **The grace lengths** (0.3 s and 1 s) are model guesses.
- **The FOV key assumes** the look gain changes with the render FOV.
  - If it doesn't, scoping costs one unneeded measurement (a twitch).
  - A gain change without a FOV change (sensitivity) is only caught by the A1 stops.
  - The render FOV is stale while F11 hides the SDK UI.
- **A6 cost:** every lock is now at least 0.3 s after the press.
- **Strength 0.6 at 3 frames of lag** stops "view shaking" with a hand on the mouse at 30 m. That is right by the
  model, but it would show up as stops at the top of the slider if the real lag is 3 frames.
- **A7:** the check-then-read gap remains, and the offsets are unconfirmed.
- **The rest:** everything in section 8, and Agent 2's section 6 list (what can't be checked without the game). Every
  number above is from the scratch model.

### Least sure (fixed build)

**A2's read:**

- **The worry:** whether `Digital` on `eIAKBMShoot` reads true on a click at all, and for how long. If it doesn't,
  A2 does nothing.
- **When it shows:** step 3a, in the first minutes of the test.
- **Close second:** whether Hitman's real recoil, and its recovery, fit inside the 0.3 s and 1 s graces (step 4a).

## 13. Hard lock and faster lock-on

Date: 2026-12-17. Prompt: the Agent 1 hard-lock prompt (from the user's first in-game test, 2026-12-17). SDK branch
`aimbot`, commits `d94a2038..4827dc27`, 9 commits, local only: not pushed, not installed. Every commit built with
`BUILD OK`, exit 0 and zero `warning C`, and every one is signed. Diff: `AimAssist.cpp` and `AimAssist.h` only, +442 /
−79. The DLL still imports only `ZHMModSDK.dll` and `kernel32.dll` (`dumpbin /imports`: no `user32`, no `SendInput`,
`mouse_event`, hooks or raw input). Nothing ran in the game. Install steps are unchanged (section 9).

What the user saw, and why:

1. **Slow lock.** Every press waited for the A6 settle (at least 0.3 s), then turned at most 0.5 deg per frame with
   k = 0.3. Model, cached gain, 5 deg off at 10 m: 0.43 s to within 1 deg at 165 fps, 0.63 s at 60 fps; 30 deg off:
   0.87 s and 1.85 s.
2. **The mouse still moved the view.** By design: the detour added our delta to the user's value.
3. **Through walls.** Expected, no line-of-sight check in v1. Unchanged.

| Commit | Goal | Change |
|---|---|---|
| `1b7678cf` | 1, 3, 4 | Hard lock in the detour: our value replaces the user's. The user's raw input kept apart as "ignored". Tickbox, on by default |
| `96ecd94a` | 2 | Cached gain: lock on the press frame. The aim-in is watched while tracking; FOV check moved to its end |
| `0cd88044` | 2 | Predictor law, Lock speed slider (replaces 0.5 deg/frame), Strength 0.05 to 0.5, default 0.4 |
| `55b38c3b` | 2, 3 | Soft start for cached presses (1 deg/frame until the gain is seen to fit; wrong way stops) |
| `fb586024` | 3 | Camera-jump check uses the expected turn of this frame and the 2 before |
| `8d5b465b` | 3 | Total-turn cap 2x FOV + 20 deg (was FOV + 20) |
| `892d5431` | 2 | First press: both axes calibrated at once, 2 quiet frames before the drift (aimbot only) |
| `dc35ee5c` | 5 | Status and dump: press to lock / within 1 deg / on the head, soft start end, largest value sent; trace column for ignored mouse |
| `4827dc27` | - | Two StartAimbot comments fixed |

### 13.1 Goal 1: hard lock

- **Detour** (`ZInputAction_Analog`): nothing changes on the way in. With "Find look inputs" off and no output it still
  returns `Continue` after the same two atomic loads. `FindLookDelta` still decides whether the output is live:
  - one of the two chosen names;
  - its owner's toggle on;
  - right mouse held as read at the start of the last game frame;
  - SDK panel not focused;
  - last publish at most 50 ms old.

  It now also returns the replace flag. With the flag set the call returns our value only: the publish's delta the
  first time per axis (A5), then 0 for every later call, dead-zone frame and calibration zero frame. The user's raw
  value is recorded only as "ignored" (largest |value|) and goes nowhere else.
- **When the flag is set:** every aimbot publish carries `m_HardLock` from the press's settings, read at the press
  (sliders and tickboxes apply from the next press). The aimbot publishes on every frame from the lock to the stop:
  calibration (including its quiet, drift and settle zero frames) and tracking (including dead-zone frames). So from
  the lock on, the user's mouse does nothing on those two names.
- **When it isn't:** before the lock (the first press's 0.3 to 0.5 s settle, where nothing is published) the mouse
  works as usual. That is the prompt's "no lock" case. The nudge test always publishes with the flag off: it stays
  additive.
- **Order:** `PublishLookOutput` stores the flag, then the owner, the deltas, then the time stamp. `ClearLookOutput`
  clears the flag first, then the deltas, then the time stamp.
- **UI:** "Hard lock (ignore my mouse while locked)" under the sliders, ticked by default, with a line saying release
  or End gives the mouse back. Unticked = the old additive behaviour, same control law.
- **A3 bookkeeping:** `LookFrame`'s user fields only count input that reached the game. Under the hard lock they stay
  0, so the progress window, turned-away count, sign-change count, camera-jump expected turn, the calibration's "not
  kept" rule and the soft start all see only what was applied. An ignored hand can't trip "not consumed", "turned
  away" or "gain no longer fits". With the hard lock on, a calibration is cached even if the hand moved (its input
  didn't reach the game).

### 13.2 Goal 2: faster lock-on

**Cached gain: lock on the press frame.** `UpdateAimbot` runs the first `StepAimbot` on the press frame itself
(unless that frame is a frame gap). The settle is skipped; the target is chosen, tracking starts and the first output
goes out that frame. What the settle protected, and what replaced it:

- *Nothing is measured on a cached press,* so the aim-in camera move can't spoil a gain.
- *The aim-in can still move the camera while tracking,* which the progress check would read as a wrong gain. So
  until the aim-in is over (render FOV still under 0.05 deg a frame for 5 frames and 0.3 s since the press, or 0.5 s:
  the A6 numbers), progress windows give no verdict. A 10-frame window starts when it ends.
- *A1's FOV key* used to be checked at the lock, after the settle. At the press the FOV is still the hip FOV, so the
  check moved to the end of the aim-in: over 10% from the cache's FOV stops the press ("render FOV differs from the
  cached gain's") and drops the cache. The next press measures again. See deviations.
- *Kept:* the first press of a scene still waits the full A6 settle, because the calibration measures the gain and
  the aim-in would spoil it.

**Lock speed.** "Lock speed (deg/s)" slider, 60 to 1440, default 720. It replaces F1's 0.5 deg/frame cap in tracking
only, which runs only once the gain is known: cached, or measured this press. The cap is on the turn vector (yaw and
pitch together), `Lock speed x min(frame time, 1/30 s)`, so a hitch can't make one big step. No u_ref cap in
tracking. The calibration pulses keep F1 unchanged: 0.5 u_ref per frame, each axis stopped at 2 deg.

**Strength ceiling: a predictor instead of a raised k.** The old law `u = k e / g` rings because of the lag: input
already sent but not yet seen is sent again. The new law takes the turn still on its way off the error first:

`v = k (e - g c)`, `u = v / g` per axis,

where `c` is the input the game took since the last frame (ours plus the user's applied part, 0 under the hard
lock). Linear model, plant `e[n+1] = e[n] - a v[n+1-L]`, where `a` = (real gain / used gain) x orbit factor:

| Law | Largest stable a at L = 1 / 2 / 3 | Frames to 1% at a = 1, L = 1 / 2 / 3 | Overshoot at a = 1, L = 1 / 2 / 3 |
|---|---|---|---|
| Old, k = 0.3 (default before) | 3.99 / 3.32 / 2.05 | 13 / 9 / 24 | 0 / 1% / 26% |
| Old, k = 0.6 (max before) | 3.33 / 1.66 / 1.02 | 8 / 20 / never | 0 / 44% / rings |
| Predictor, k = 0.3 | 3.99 / 3.99 / 2.80 | 19 / 14 / 14 | 0 / 0 / 6% |
| **Predictor, k = 0.4 (default)** | **2.99 / 3.49 / 2.29** | **15 / 11 / 17** | **0 / 0 / 16%** |
| Predictor, k = 0.5 (max) | 1.99 / 2.99 / 1.99 | 14 / 9 / 18 | 0 / 0 / 28% |
| Predictor, k = 0.6 | 1.33 / 2.66 / 1.32 | | |
| Predictor, k = 0.7 | 0.85 / 2.42 / 0.85 (rings with the right gain at L = 1 or 3) | | |

So Strength now runs 0.05 to 0.5, default 0.4. The ceiling went down in k but the loop is faster: the old ceiling
existed because k e rings with lag, and the speed came from removing the 0.5 deg cap. A1's upper progress bound
min(2.5, 0.9 / k) stays: 2.25 at k = 0.4 and 1.8 at k = 0.5, below the stable limit at every lag.

**Soft start (cached presses only).** A cache can be wrong (another weapon, a sensitivity change, a wrong sign).
Until the camera has been seen turning 0.5 to 2 times what the cached gain expects (checked once 0.3 deg is
expected), the turn is capped at 1 deg a frame. A ratio of -0.5 or less stops the press ("turned the wrong way at the
start") and drops the cache. Within 1 s of a shot the check starts over (recoil). The status shows when it ended.

**First press.** The twitch stays, faster:

- Both axes are calibrated at once (aimbot only; the nudge keeps its sequential run).
- 2 zero frames come first, so mouse input already on its way at the lock (the hard lock replaces it from the lock
  on) doesn't land in the drift. Without them a moving hand gave "not consumed" in the model.
- Then 3 drift frames, the pulses (0.5 u_ref per frame on both axes, each stopped at 2 deg or 6 frames, F1
  unchanged), and 3 settle frames.
- Model: 11 / 12 / 13 frames at L = 1 / 2 / 3, against 18 / 20 / 22 before. At 165 fps that is 73 ms at L = 2, at
  60 fps 200 ms.
- Same gain to 5 digits, with or without drift. With input in flight at the lock the old run gave "not consumed" and
  the new one the right gain.
- The twitch is about 3.9 / 5.2 / 6.5 deg (both axes together) at L = 1 / 2 / 3, the same size as before.
- Why not smaller: the size is set mostly by the lag, not the pulse. The 2 deg stop is seen 1 to 3 frames late, so
  each axis turns about 3 to 4.5 deg. A smaller pulse would shrink that, but the drift correction would then be a
  bigger share of the turn the whole scene's cached gain rests on. The prompt keeps F1's caps, so I left them.
- The lock itself still comes after the A6 settle: 0.33 s (165 fps) / 0.38 s (60 fps) after the press.

### 13.3 Model numbers (`hl_model.py`, scratch)

The model is the per-press model from section 12 extended:

- both builds, both laws;
- aim-in: camera distance and FOV settling over about 0.3 s, cache measured at the settled FOV;
- camera orbit factor from 4.1 m (pessimistic);
- walking target 1.5 m/s across;
- L = 1 to 3 frames;
- the checks as built: the 3-frame jump history, the 0.9 / k ratio bound, 2x FOV + 20 for the new build and FOV + 20
  for the old.

The old build is `d94a2038` (k 0.3, 0.5 deg cap, settle on every press). 90 and 180 deg start errors can't happen in
the build (the FOV slider stops at 60 deg and the cone check at 2x FOV), so those rows are loop-only, with caps off.

**A. Cached gain, press to within 1 deg / press to on the head (dead zone), ms, L = 1, 2, 3.** FOV 15 for 5 deg, 30
for 30 deg, 720 deg/s. "never" for walking targets means the miss stays above the 3 cm dead zone; table D gives the
miss.

| fps | start error | build | still 10 m | still 50 m | walking 10 m | walking 50 m |
|---|---|---|---|---|---|---|
| 165 | 5 deg | old | 424/491, 430/479, 436/473 | 388/455, 394/430, 400/485 | 473/never, 479/never, 485/521 | 394/never, 400/never, 406/509 |
| 165 | 5 deg | **new** | **42/267, 36/273, 42/279** | **30/109, 30/67, 36/121** | **42/never, 42/never, 42/never** | **30/never, 30/never, 36/121** |
| 165 | 30 deg | old | 861/927, 867/921, 873/909 | 715/782, 721/758, 727/818 | never | 733/never, 739/782, 745/848 |
| 165 | 30 deg | **new** | **115/267, 91/273, 79/279** | **85/182, 61/103, 61/212** | **121/never, 91/never, 79/never** | **85/never, 61/never, 97/never** |
| 165 | 90 deg | old | 1764/1830, 1770/1824, 1776/1812 | 1479/1539, 1485/1521, 1491/1576 | 1964/never, 1970/never, 1976/2012 | 1509/never, 1515/1558, 1521/1624 |
| 165 | 90 deg | **new** | **206/285, 182/273, 170/279** | **164/255, 133/188, 170/236** | **212/never, 188/never, 170/never** | **164/never, 139/never, 170/230** |
| 165 | 180 deg | old | 2515/2582, 2521/2576, 2527/2564 | 2503/2570, 2509/2545, 2515/2600 | 2261/2333, 2267/never, 2273/never | 2558/never, 2564/2606, 2570/2673 |
| 165 | 180 deg | **new** | **285/352, 261/321, 248/309** | **267/345, 242/291, 242/333** | **291/never, 267/never, 255/never** | **273/never, 248/never, 242/333** |
| 60 | 5 deg | old | 633/817, 633/783, 650/767 | 533/700, 550/633, 567/800 | 883/never, 900/never, 917/never | 567/never, 583/never, 600/never |
| 60 | 5 deg | **new** | **133/400, 117/367, 133/367** | **83/333, 83/300, 100/350** | **217/never, 183/never, 150/never** | **83/never, 83/never, 100/never** |
| 60 | 30 deg | old | 1833/2017, 1850/2000, 1867/1967 | 1433/1617, 1450/1550, 1467/1717 | never | 1517/never, 1533/never, 1550/never |
| 60 | 30 deg | **new** | **317/517, 250/417, 167/333** | **250/450, 150/300, 233/467** | **367/never, 283/never, 167/never** | **250/never, 150/never, 233/400** |
| 60 | 90 deg | old | never | 3533/3700, 3533/3633, 3550/3800 | never | 3733/never, 3750/never, 3767/never |
| 60 | 90 deg | **new** | **417/617, 333/500, 250/450** | **333/550, 233/367, 200/517** | **483/never, 367/never, 267/never** | **350/never, 233/never, 200/never** |
| 60 | 180 deg | old | never | never | never | never |
| 60 | 180 deg | **new** | **500/700, 417/583, 350/533** | **450/667, 350/483, 317/617** | **567/never, 467/never, 367/never** | **467/never, 367/never, 317/never** |

Within 1 deg is 5 to 14 times sooner. The dead-zone entry at 10 m (about 0.27 s at 165 fps) is held back by the
modelled aim-in: the camera is still dollying in, so the error doesn't stop moving (the entry needs under 0.02 deg a
frame). How long the real aim-in takes is a guess.

**B. First press of a scene (calibration), still target, press to lock / to within 1 deg / to on the head, ms,
L = 1, 2, 3.**

| fps | start error | old 10 m | new 10 m | old 50 m | new 50 m |
|---|---|---|---|---|---|
| 165 | 5 deg | 333/570/636, 333/594/648, 333/624/667 | 333/461/533, 333/461/521, 333/455/485 | 333/533/594, 333/564/594, 333/588/679 | 333/442/521, 333/442/491, 333/448/533 |
| 165 | 14 deg | 333/727/794, 333/758/806, 333/788/824 | 333/485/558, 333/479/539, 333/473/527 | 333/648/715, 333/679/715, 333/709/800 | 333/467/539, 333/461/509, 333/455/545 |
| 60 | 5 deg | 383/1033/1200, 383/1100/1250, 383/1183/1283 | 383/733/933, 383/733/900, 383/717/800 | 383/933/1100, 383/1000/1100, 383/1083/1333 | 383/683/900, 383/683/817, 383/700/933 |
| 60 | 14 deg | 383/1467/1650, 383/1550/1683, 383/1617/1733 | 383/800/983, 383/783/933, 383/750/900 | 383/1250/1433, 383/1333/1433, 383/1417/1667 | 383/733/950, 383/717/850, 383/700/967 |

**C. Lock speed**, cached, 30 deg off at 10 m, still, L = 2, FOV 30: press to within 1 deg / on the head, ms, and
the largest look value sent in one frame (game units; the user's own mouse showed about 30 a frame in the u_ref
sample).

| Lock speed | 165 fps | 60 fps |
|---|---|---|
| 90 deg/s | 448/509, 8 units | 517/683, 23 units |
| 180 deg/s | 218/285, 17 units | 317/483, 46 units |
| 360 deg/s | 127/273, 34 units | 267/433, 93 units |
| 720 deg/s (default) | 91/273, 68 units | 250/417, 174 units |
| 1440 deg/s (max) | 79/273, 135 units | 250/417, 174 units |

At 60 fps 720 and 1440 are the same: the loop (k = 0.4 of the remaining error) is the limit, not the cap. At the
default the largest value is 2 to 6 times u_ref (30, sampled while moving the mouse slowly), on the first frame or
two.

**D. Walking 1.5 m/s across, cached, mean / largest miss at the head after first on target, cm, L = 1, 2, 3.**

| | old (k 0.3) | new (k 0.4) |
|---|---|---|
| 165 fps, 10 m | 4.0/4.2, 4.0/4.2, 4.0/4.2 | 4.3/4.6, 4.3/4.5, 4.3/4.5 |
| 165 fps, 50 m | 3.3/3.3, 3.3/3.3, 5.1/8.6 | 3.4/3.5, 3.4/3.4, 3.4/3.5 |
| 60 fps, 10 m | 11.0/11.5, 11.0/11.4, 11.0/11.4 | 11.8/12.6, 11.7/12.5, 11.7/12.2 |
| 60 fps, 50 m | 9.0/9.2, 9.0/9.0, 9.0/9.2 | 9.5/10.4, 9.5/9.7, 9.4/9.6 |

A walking target is about as good as before. The predictor doesn't lead a moving target; v1 still has no target
prediction.

**E. False stops, right gain, hands off, as built** (3-frame jump history, 2x FOV + 20). 1152 runs per Strength: L 1
to 3, 60/165 fps, 6/10/30/50 m, still and walking, lock 1/5/14 deg, orbit 2 and 4.1 m, aim-in gain 0.85 and 1.0,
cached and first press.

| Strength | Stops |
|---|---|
| 0.3 | 48 total-turn stops, all walking targets (by design) |
| 0.4 (default) | 48 total-turn stops, all walking targets |
| 0.5 (max) | 48 total-turn stops (walking); 4 "gain no longer fits", first press, L = 3, 165 fps, ratio 1.85 to 2.06 against the 1.8 bound |

With the old 2-frame jump history (this frame and 1 before), Strength 0.5 also gave 22 "camera jumped" in 1152 runs,
all at L = 3, 60 fps, lock 14 deg; 0.3 and 0.4 gave none either way.

The walking stops come late: in this sweep only at 6 m, after 1.7 to 2.2 s (none at 10 m or farther within 2.5 s).
A 5 deg lock at 60 fps follows for 3.3 s at 6 m and 6 s at 10 m. With FOV + 20 kept, a target walking at 6 m was
dropped after as little as 0.5 s.

**F. Wrong cached gain, k = 0.4, hands off, 36 runs each.** Worst swing the wrong way, soft start off -> on:

| Real / cached | Soft start off | Soft start on (as built) |
|---|---|---|
| -1 (wrong sign) | turned away 23, left the cone 13; swing 25.7 deg | wrong way at the start 34, turned away 2; swing 2.2 deg, stop after 12 to 133 ms |
| 0.33 | gain off 18, no stop 18 | gain off 19, no stop 17 (slow, then on the head) |
| 0.5 | no stop | no stop |
| 2 | no stop 22, shaking 14; swing 2.0 deg | no stop 29, shaking 7; swing 0.4 deg |
| 3 | camera jumped 25, shaking 7, no stop 4; swing 6.1 deg | shaking 23, wrong way 3, no stop 10; swing 4.1 deg |
| 4 | camera jumped 32, shaking 4; swing 6.8 deg | camera jumped 27, shaking 5, wrong way 4; swing 6.8 deg |

**G. Hand on the mouse and recoil, k = 0.4, 72 runs each (L 2/3, 60/165 fps, 10/50 m, still/walking, 9 seeds):**

| Case | Stops | Mean / largest miss |
|---|---|---|
| Hands off, hard lock | none | 4.5 / 11.9 cm |
| Hand resting (30% of frames, 1 to 2 counts), hard lock | none | 4.5 / 11.9 cm (identical: ignored) |
| Hard swing ±300 counts every 6 frames, hard lock | none | 4.5 / 11.9 cm |
| Hand resting, hard lock off | none | 7.6 / 13.7 cm |
| Hand moving (90%, up to 10 counts), hard lock off | 5 "shaking" | 34.5 / 65.3 cm |
| Hard swing, hard lock off | 72 "left the cone" (the swing pulls the view off) | - |
| First press, hand moving, hard lock | none | 4.3 / 11.7 cm |

Recoil: 512 runs (L 2/3, 10/50 m, still/walking, kicks 0.5 to 6 deg, recovery none to 1 s, 3 spaced or 4 fast
shots): no stop. One run tripped "wrong way at the start" before the soft start's 1 s recoil restart was added.

### 13.4 Goal 3: every stop kept

| Stop | Status |
|---|---|
| Right mouse released, Aimbot unticked, End, panel focus, pause/menu/loading (frame gap, 50 ms output age), scene clear | Unchanged. They also end the replace at once (13.5) |
| Target dead, gone, out of range, too close, left the cone (A4 wide cone) | Unchanged |
| Camera far from 47, camera moved over 1 m | Unchanged |
| Camera jumped (forward) | Limit now 3x the largest expected turn of this frame and the 2 before (was this and 1 before). At 3 frames of lag a fast lock's turn lands 2 frames after it was reported; with 1 frame back the model stopped falsely at Strength 0.5 (22 of 1152 runs, E) |
| Total turn | 2x FOV + 20 deg (was FOV + 20). The camera orbits 47, so a near target needs more turn than its angle: at the cone edge, 6 m from 47, 4.1 m orbit, the model needs 29 / 54 / 103 deg at FOV 15 / 30 / 60, over FOV + 20 (35 / 50 / 80) at FOV 30 and 60. 2x FOV + 20 gives 50 / 80 / 140. A walking target still ends on it, later (E) |
| Turned away 6 frames, shaking (A1), progress check (F2, A1 first window), recoil grace (A2) | Unchanged, fed with applied input only (A3). Progress windows give no verdict during a cached press's aim-in |
| Calibration "not consumed" | Unchanged threshold, now per axis on the both-axes run |
| New: render FOV differs from the cache's (end of aim-in) | Moved from the lock; now stops the press |
| New: turned the wrong way at the start | Soft start, cached presses |

### 13.5 Goal 4: the user always gets the mouse back

- **Release right mouse:** `ReadAimKey` stores the key state once per game frame, before anything else. The next
  detour call after that frame's read gets `nullopt` from `FindLookDelta` and returns the user's value. The same
  frame, `UpdateAimbot` stops the press and `ClearLookOutput` drops the replace flag. So the mouse is back within one
  game frame of the release (the game reads the key and the look names in the same frame; how they are ordered inside
  the frame is unknown).
- **End:** `HandlePanicKey` unticks Aimbot. From the next detour call `IsLookOwnerEnabled` is false and the user's
  value goes through. The same frame it stops the press and clears the output.
- **Panel focus, pause, menu, loading:** focus is checked in `FindLookDelta` on every call. With no game-thread
  update the output is over 50 ms old within 50 ms and stops applying. Scene clear clears from the hook.
- **No path leaves the user's input replaced after a stop:** every stop goes through `StopAimbot`, which clears the
  flag first. Nothing is replaced unless a publish is under 50 ms old, so a missed clear would end within 50 ms. A
  new press publishes nothing until its lock.
- **One race:** a detour call that is already past its time-stamp check when the clear starts can return our
  last value (or 0) once. That is one call, the same race the add path had.
- **Everything off:** the detour's first lines are unchanged: two atomic loads, then `Continue`.

### 13.6 Every code path where the returned value differs from the user's

The detour is the only place that changes a value the game gets. In `ZInputAction_Analog`:

1. **Replace (hard lock).** All of these hold: "Find look inputs" off or on (no effect), output time stamp non-zero,
   the name not truncated, `FindLookDelta` returns a delta, and that delta's replace flag is set.
   - `FindLookDelta` returns a delta when the name is one of the two chosen slots, the owner's toggle is on, right
     mouse was held at the last frame's read, the panel isn't focused and the last publish is at most 50 ms old.
   - The flag is set only by aimbot publishes of a press that started with Hard lock ticked: lock to stop,
     calibration and tracking.
   - The call returns our delta (first call per publish per axis), or 0 (already taken, a zero frame, or a non-finite
     delta). The user's value is dropped.
2. **Add.** The same conditions, with the flag clear (the nudge test, or the aimbot with Hard lock unticked), and the
   delta non-zero and finite: it returns the user's value plus our delta. This is the path as it was.
3. **The clear race** (13.5): one call at most after a stop can still take path 1 or 2.

Every other call returns the game's own value (`Continue`, or `Return` with the original value when recording).
`RecordLookInput` only reads it. Nothing else writes game memory beyond the existing `AddBindings` call.

### 13.7 Deviations

- **FOV mismatch on a cached press stops it** (and drops the cache) at the end of the aim-in, instead of dropping the
  cache before the lock. The lock now comes before the aim-in is over, so the check had to move after it. It costs
  one extra press after switching to a scope or precision aim (the next press measures again, with the twitch).
- **Strength: max 0.6 -> 0.5, default 0.3 -> 0.4.** The prompt allowed raising the ceiling if the model showed it
  stable. With the predictor, k = 0.5 is the most that stays stable at 1 to 3 frames with a gain up to 2x off (k =
  0.6 only up to 1.3x). At a = 1 and 2 frames of lag, k = 0.4 reaches 1% in 11 frames with no overshoot; the old law
  at 0.6 took 20 frames with 44% overshoot.
- **Total-turn cap 2x FOV + 20** (see 13.4).
- **Soft start** wasn't asked for. It is what makes the immediate lock safe with a wrong cache: a wrong sign swings
  2.2 deg instead of 25.7. It adds a new stop.
- **Lock speed** is applied to the combined yaw/pitch turn, with the frame time capped at 1/30 s.
- **Both-axes calibration** counts the user's applied input as calibration input (it is 0 with the hard lock on).
  With the hard lock off and a moving hand, the old run didn't count it. The cache is not kept in that case either
  way.
- **The hard lock covers the whole lock:** the calibration's zero frames and the dead-zone frames too, so the mouse
  can't nudge the view while "on the head". It doesn't cover the first press's settle (no lock yet).

### 13.8 Untested

- Nothing ran in the game. Every number above is the scratch model's.
- Whether the game turns the view from anything besides the two look names (for example `KBMMouseMotionX/Y`, seen
  in the "Find look inputs" table). If it does, the mouse still moves the view under the hard lock (test H3).
- Whether returning 0 on the second and later calls per frame does anything else in the game (calls per frame were
  measured at 1.0, so there may be none).
- The real aim-in on a cached press (how long the camera dollies, whether it turns the forward). It decides the
  dead-zone time at 10 m and whether the soft start or the first progress window reads it as a gain problem.
- 1440 deg/s at 165 fps against the camera-jump limit in the real game (the model shows no stop).
- Strength 0.5 at 3 frames of lag (model: 4 false "gain no longer fits" in 1152 runs).
- **Whether the look gain stays linear at large values.** The gain is measured with pulses of about 15 units and the
  soft start caps at 1 deg a frame (also about 15 units). After that, tracking sends up to about 68 units per frame at
  165 fps and 175 at 60 fps (table C). The model's camera is linear at every size. If the game clamps, smooths or
  accelerates large values, the first 10-frame window after a big turn will read under 0.4: "gain no longer fits"
  and a dropped cache on big locks only. Lower Lock speed would make it go away (H7 checks this).
- **A cached press picks its target from the hip camera,** before the aim-in moves it, and the total turn and cone
  are measured from that forward. With several NPCs near the crosshair the pick can differ from what the aimed view
  would choose, and the aim-in's own camera move counts toward the total turn. Section 11's FOV 2 step, repeated as a
  cached press, shows it.
- Everything in section 10 and section 12's "left open".

### 13.9 Least sure

**Leaks on another input.**

- **The worry:** the hard lock replaces only `eIAKBMLookHorizontal` / `eIAKBMLookVertical`. If Hitman also turns the
  camera from a raw mouse action, a hard swing will still move the view while locked.
- **When it shows:** test H3, at once.
- **What then:** report it. Replacing another name is a new decision, and that name's scale is unmeasured.

**Close second: the immediate cached lock during the aim-in.** It rests on a guessed aim-in shape. If the real
aim-in turns the forward by more than half the expected turn against our turn in the first frames, the soft start
could stop with "turned the wrong way at the start" on a good cache (test H2: watch for that message).

### 13.10 In-game test script: Hard lock

Offline, Paris, practice on non-hostile NPCs, mouse. Do section 11's step 0 (nothing ticked: aim and fire normally),
step 1 (look names and u_ref) and step 2b (the nudge test still works; it shares the changed detour) first. Then tick
**Aimbot**, leave the sliders at their defaults (Strength 0.4, Lock speed 720, FOV 15, Hard lock ticked), and close
the panel.

Every step: Insert, **Dump aimbot result to log**, and note the "from the press" line (lock / within 1 deg / on the
head, in seconds and frames; frame 0 is the press frame).

- **H1. First press of a scene: timing.** New scene or level start. NPC standing 10 to 20 m away, inside about 10 deg
  of the crosshair. Hold right mouse, hand off the mouse.
  - Expect: 47 aims in, about 0.3 to 0.4 s later one short diagonal twitch of a few degrees, then the view goes to the
    head.
  - Model: lock 0.33 s (165 fps) to 0.38 s (60 fps), within 1 deg 0.45 to 0.8 s, on the head 0.5 to 1 s. Before:
    within 1 deg 0.5 to 1.6 s.
  - The dump says "measured this press" and the cache "measured this scene".
- **H2. Cached press: timing.** Let go, put the crosshair a few degrees off the same NPC, press again.
  - Expect: no twitch. The turn starts as 47 raises the gun. "lock 0.00 s (frame 0)". Within 1 deg in about 0.05 s
    (165 fps) to 0.15 s (60 fps) for 5 deg. On the head by about 0.3 to 0.4 s. "Soft start over" a few hundredths of
    a second after the press.
  - If the press stops with "turned the wrong way at the start" on a good cache: least sure (13.9). Report the dump
    and the trace.
- **H3. Hard mouse swing while locked.** Once on the head, swing the mouse hard left and right for 2 s, still holding
  right mouse.
  - Expect: the view stays on the head, with no shake. The dump shows "ignored by the hard lock" well above 0, and
    "user mouse input that reached the game" 0 for tracking.
  - If the view follows the mouse even partly, the game turns the camera from another input. Let go, untick Aimbot,
    report the dump and trace.
- **H4. Release gives the mouse back.** While locked, start swinging and let go of right mouse mid-swing.
  - Expect: the view follows the mouse from the very next frame, with no stuck or dead moment. 47 lowers the gun as
    usual.
- **H5. End gives the mouse back.** While locked and swinging, press End, keeping right mouse held.
  - Expect: the view follows the mouse at once and 47 keeps aiming, normally. Aimbot is unticked, and the status
    says "stopped: panic key (End)".
  - Tick Aimbot again for the next steps.
- **H6. Untick Hard lock (old behaviour).** Untick **Hard lock**, close the panel, lock as in H2, then move the mouse
  gently.
  - Expect: the mouse adds to the turn as before. The view moves with it and the aimbot pulls back to the head. The
    dump shows "hard lock off" and "ignored" 0.
  - Tick Hard lock again.
- **H7. Lock speed low and high.** Lock on an NPC about 15 deg off with Lock speed 60, then 1440 (between presses).
  - Expect at 60: a slow, even turn, a quarter of a second or more for 15 deg.
  - Expect at 1440: about as fast as 720 at 60 fps, a little faster at high fps.
  - No stop at either. Note "largest look value sent" for both (model at 165 fps: about 6 units at 60 deg/s, 135
    at 1440).
  - Then lock on an NPC about 15 deg off at 90 and at 1440, a few presses each, and compare the dump's "last turn
    ratio". It should be about the same (0.6 to 1.5). If 1440 gives a lower ratio or "gain no longer fits" and 90
    doesn't, the game doesn't scale large look values linearly (13.8).
  - Put it back to 720.
- **H8. Walking NPC.** Lock on an NPC walking across at about 10 m.
  - Expect: the "x" stays on the head, a little behind (model: about 4 cm at 165 fps, 12 cm at 60 fps).
  - After a few seconds of following, "stopped: total turn over 2x FOV + 20 deg" is expected, not a bug.
- **H9. Fire while locked (recoil).** On the head, fire 3 shots about 0.5 s apart, then 4 quickly.
  - Expect: no stop, and the view comes back to the head after each kick. "Shots seen" counts them.
- **H10. Hand on the mouse.** Lock with your hand resting on the mouse (small involuntary movement).
  - Expect: no stop and no wobble. "ignored" a small number, "reached the game" 0.
- **H11. Scope (if a scoped weapon is at hand).** Calibrate with the pistol (H1), then switch to the scoped weapon and
  press.
  - Expect: "stopped: render FOV differs from the cached gain's", and the cache note "dropped: render FOV changed".
    The next press twitches once and then works.
- **H12. Menu while locked.** Hold right mouse on the head, press Esc.
  - Expect: the menu works normally with the mouse. Back in the game: no turning until a new press.

What to report:

| You see | Meaning |
|---|---|
| H3: the view follows the mouse while locked | Another input turns the camera. Report; don't work around it |
| H4 / H5: a dead or stuck moment after release or End | Bug. Report the trace (the "ignored" column shows frames still replaced) |
| H2: "turned the wrong way at the start" with a good cache | The aim-in confuses the soft start (13.9). Report |
| H2: twitch on every press | The cache is dropped each time. The dump's cache note says why |
| "gain no longer fits" or "view shaking" at the defaults | Report the dump: ratio, sign changes, trace |
| "camera jumped" at Lock speed 1440 | The jump limit is too tight for the real lag. Report |
| H7: a stop at Lock speed 60 | Report: the slow turn shouldn't trip anything |
| "gain no longer fits" only on big locks, gone at Lock speed 90 | Large look values aren't linear (saturation, 13.8). Use a lower Lock speed and report the two dumps |

**Pass:** steps 0, 1 and 2b of section 11 as before. H1 and H2 faster than the first test. H3: the view doesn't
follow the mouse. H4 and H5: the mouse is back at once. H6 behaves like the old build. H7 to H12 as described.

## 14. Fight tracking

Date: 2026-12-17. Prompt: `docs/handoff-prompts/agent-1-aimbot-tracking.md` (after the user's ten-NPC fight). SDK
worktree `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-aimtune`, branch `aimtune` off `aimbot` at `4827dc27`.
Commits `4827dc27..8ee256b1`: 7 commits, all signed (`G`), local only, not pushed, not installed. Every commit built
with `BUILD OK` and zero `warning C`. Diff: `AimAssist.cpp` and `AimAssist.h` only, +468 / −60. `dumpbin /imports`:
still only `ZHMModSDK.dll` and `kernel32.dll`, no input, hook or raw-input API. Nothing ran in the game. Install steps
are unchanged (section 9), with the DLL from the worktree:
`C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-aimtune\_build\x64-Release\Mods\AimAssist\AimAssist.dll`.

Setup note: the new worktree had no submodules, so its first build failed. I cloned them from the main clone's local
copies. Doing that, `git config submodule.*.url` wrote local paths into the **shared** `.git/config` of the main clone,
because worktrees share one config. I set the three URLs back to the GitHub ones from `.gitmodules` right after.
Nothing else in the main clone was touched, and no branch was switched or built there.

### 14.1 Diagnosis (before any change)

**1. What ends a press in `4827dc27`, and what the window shows.** Every stop goes through `StopAimbot`. It clears
the output, so the user's mouse comes back, and sets the phase to Stopped. After that, `UpdateAimbot` locks again only
on a new press edge (release, then press).

| Ends the press | Status | Drops the gain cache |
|---|---|---|
| Right mouse released, Aimbot unticked, End, SDK panel focus, frame gap over 100 ms (pause, menu, load), scene clear | "stopped: ..." | Only the scene clear |
| No player, camera not usable, camera over 10 m from 47, camera moved over 1 m or turned more than the input explains | "stopped: ..." | no |
| **Target died** (`IsAlive` false) | "stopped: target died" | no |
| Target gone (not in the actor list, or moved over 2 m in a frame), out of range, too close, outside 2x FOV | "stopped: target ..." | no |
| Total turn over 2x FOV + 20 deg since the lock | "stopped: total turn ..." | no |
| Turned away 6 frames, view shaking, progress "not consumed" / "gain no longer fits", soft start "turned the wrong way", render FOV differs from the cache's | "stopped: ..." | **yes**, so the next press twitches (calibration) |
| Calibration pulse not consumed | "stopped: look input not consumed" | (nothing cached) |

**Killing the locked NPC ends the lock until the user lets go and presses again.** In a fight, every kill costs a
release, a press and 47's aim-in again. Meanwhile the cyan x stays on the corpse until the release.

**2. Moving targets, `4827dc27` law (lead 0), cached lock 5 deg off, 2 frames of lag.** Steady error = mean from 1 s
after the lock; t1 = lock to within 1 deg.

| Target | 60 fps: steady error, t1 | 165 fps: steady error, t1 |
|---|---|---|
| Crossing 1.5 m/s, 10 m | 0.47 deg = 12.0 cm, 167 ms | 0.17 deg = 4.3 cm, 48 ms |
| Crossing 1.5 m/s, 30 m | 0.17 deg = 9.9 cm, 117 ms | 0.06 deg = 3.6 cm, 36 ms |
| Crossing 4 m/s, 10 m | 0.91 deg = 27.8 cm, 1483 ms; total-turn stop at 2.5 s | 0.33 deg = 10.0 cm, 61 ms; total-turn stop at 2.4 s |
| Crossing 4 m/s, 30 m | 0.42 deg = 26.0 cm, 133 ms | 0.15 deg = 9.4 cm, 42 ms |
| Approaching 1.5 / 4 m/s, 10 m | 0.21 / 0.37 deg = 3.7 / 4.6 cm | 0.19 / 0.28 deg = 3.7 / 3.9 cm |
| Approaching 1.5 / 4 m/s, 30 m | 0.07 / 0.09 deg = 3.3 / 4.0 cm | 0.07 / 0.08 deg = 3.5 / 3.9 cm |

The known tracking lag: with no prediction, the law trails a target turning ω deg per frame by roughly
ω (1/k + 1) ≈ 3.5 ω at k = 0.4. So the error grows with speed and with the frame time.

- At 60 fps a **running** NPC is followed 26 to 28 cm behind, which is off the head (a head is about 20 to 25 cm tall,
  15 cm wide).
- A walking NPC at 60 fps sits about 12 cm behind, at the edge of the head.
- Approaching NPCs barely turn, so they don't lag.

**3. Ten NPCs** (`fight.py`, 30 random fights per row).

- Setup: 8 to 25 m away. 4 stand, 4 walk at 1.5 m/s and 2 run at 4 m/s, in random directions. Each dies 0.4 s after
  it is locked.
- The user's release-to-press time is an assumption: 0.3 s or 0.6 s. Each press re-runs the aim-in (look gain 30%
  high for 0.3 s).
- If no NPC is inside the 15 deg cone, the user turns toward the nearest at 90 deg/s, which is also an assumption.
- Two spreads: inside ±12 deg of the crosshair, and inside ±40 deg (needs more of the user's own turning).

| Spread, fps | Build | All ten dead (median / max) | Presses | User's own turning | On the head (≤ 7 cm) at the kill |
|---|---|---|---|---|---|
| ±12 deg, 60 | `4827dc27`, re-press 0.3 s | 7.17 / 8.47 s | 10 | 0.77 s | 61% |
| ±12 deg, 60 | `4827dc27`, re-press 0.6 s | 10.08 / 11.00 s (2 of 30 unfinished in 20 s) | 10 | 2.00 s | 65% |
| ±12 deg, 60 | new, Lead 0 | 5.82 / 7.05 s | 1 | 0.51 s | 60% |
| ±12 deg, 60 | **new, Lead 1 (default)** | **5.60 / 7.03 s** | **1** | 0.48 s | **90%** |
| ±12 deg, 165 | `4827dc27`, re-press 0.3 s | 6.99 / 8.15 s | 10 | 0.71 s | 96% |
| ±12 deg, 165 | **new, Lead 1** | **5.73 / 6.99 s** | **1** | 0.50 s | **100%** |
| ±40 deg, 60 | `4827dc27`, re-press 0.3 s | 7.30 / 9.37 s | 10 | 1.02 s | 62% |
| ±40 deg, 60 | **new, Lead 1** | **6.15 / 7.25 s** | **1** | 0.82 s | **88%** |
| ±40 deg, 165 | `4827dc27`, re-press 0.3 s | 7.08 / 9.18 s | 10 | 0.99 s | 94% |
| ±40 deg, 165 | **new, Lead 1** | **6.11 / 7.22 s** | **1** | 0.81 s | **100%** |

The new build's floor is 10 × (0.4 s kill + 0.15 s retarget delay) = 5.5 s. The bigger difference is one press
instead of ten, with no pause the user has to notice. "User's own turning" is the time the model's user spends
turning to an NPC outside the cone. The aimbot only takes NPCs inside the cone, in both builds. The unfinished
fights: an NPC walked out of the 50 m range before its turn.

**4. Verdict: the hypothesis is right, with a second cause.**

- The stop after a kill makes "it doesn't follow through": one target per press.
- Second cause: at 60 fps, moving NPCs are followed 12 cm (walking) to 28 cm (running) behind. Combat NPCs run, so
  "not locking onto the head" in a fight is partly this lag, not only the head height. At 165 fps the lag is 4 to
  10 cm.
- A third cause is possible but **not confirmed** (no dump from the fight). Being shot may kick 47's camera, and that
  could trip a stop that drops the cache. The next press would then twitch (recalibrate), which would read as
  "horrible smoothing". Test F9 asks for the stop reasons to settle it.
- The scope didn't change: both causes are what the prompt asked to fix.

### 14.2 What changed

| Commit | What |
|---|---|
| `762690da` | Auto switch: a lost target (died, gone, out of range, too close, left the cone) doesn't end the press. The output is cleared, the press waits, then locks the next target after the retarget delay. Per-target state starts over and the gain is kept. Caps: 10 targets per press, 3 lost without a kill (narrowed in `8ee256b1`). |
| `a73fa10e` | "Auto switch target" tickbox (on by default, not saved), "Retarget delay (s)" slider (0 to 0.5, default 0.15). Window and dump list each switch, its reason, and the time to the next lock. |
| `b00aed99` | Lead: the locked target's velocity from its foot positions, fed forward with the orbit factor. "Lead (0 off, 1 full)" slider, default 1. Lead 0 is exactly the old law. |
| `842767cf` | Cost readout: microseconds of `UpdateAimbot` per frame (last, largest, average) and actor passes this press. |
| `cea14062` | Fix found while modelling: a 3-frame hold after a re-lock (14.3). |
| `83063d98` | Unused parameter removed. |
| `8ee256b1` | Fix found in review: a target that left the actor list no longer counts toward the 3-loss cap (below). |

### 14.3 Auto switch (`LoseTarget`, `StepWaiting`, `PickTarget`, `RelockTarget`)

- **Switch reasons:** the target died (`IsAlive` false), is gone (not in the actor list, or moved over 2 m in a
  frame), is out of range, is too close (under 1.5 m from 47, or between the camera and 47), or left 2x the FOV cone.
  These are exactly the v1 losses that used to stop the press.
- **Everything else still stops the press**, as before: release, untick, End, panel focus, pause, scene clear, no
  player or camera, camera far or jumped, total turn, turned away, shaking, the progress checks, the soft start, the
  FOV mismatch.
- **Waiting** (new phase, counted as "active", so every immediate stop and End apply):
  - On the loss, `ClearLookOutput()` runs, so from the next detour call the game gets the user's own value.
  - The x disappears, and the stored target id is set to 0.
  - Nothing is published while waiting.
  - After the retarget delay (time since the loss), each frame makes one `CollectActors` pass (bounded, at most 500
    entries) and runs `ChooseTarget`, the press's own rule: alive, in range, inside the FOV cone, smallest angle,
    ties go to the nearer.
  - A corpse is never picked again (`CollectActors` keeps only `IsAlive()` actors). The lost target is outside the
    rule (out of the cone, out of range, too close) unless it was "gone" and came back.
  - No candidate: the status reads "waiting, no target yet, your mouse is free", and it looks again next frame.
- **No flicker between live targets:** a live, valid target is never replaced. Switching happens only after a loss.
- **Re-lock** (`RelockTarget`):
  - The gain this press used, cached or measured, is kept. There is no second calibration.
  - Starts over as on a fresh lock:
    - the total-turn reference (so each target gets its own 2x FOV + 20 deg);
    - the camera-jump history;
    - the turned-away count, the sign changes and the dead zone;
    - the last errors and inputs;
    - the progress window (a 10-frame first window);
    - the soft start (1 deg a frame until the camera is seen turning as expected);
    - the wide cone (off);
    - the lead estimate.
  - Kept for the whole press: the press time, the aim-in watch, the settings, the shot count, the press-level
    timings.
- **Re-lock hold (`cea14062`):**
  - The user's mouse is free while waiting. What it sent just before the re-lock still turns the camera 1 to 2 frames
    later (the measured lag).
  - Neither the soft start nor the progress window counts that turn. In the model, a flick during the delay read as a
    wrong gain: up to 12 "turned the wrong way" / "gain no longer fits" stops in 40 fights at 165 fps with 3 frames
    of lag. Both stops drop the cache.
  - So for 3 tracking frames after a re-lock, both restart from the current pose and the forward camera-jump check is
    off (the 1 m position jump is still checked).
  - Model: 0 such stops in all 480 fights of `exp5.py` (60/165 fps, 2/3 frames of lag, flicks 0.5 to 3 deg a frame).
- **Caps per press** (so a bug can't keep turning the camera):
  - At most **10 targets** per press, the first included. Each has the 2x FOV + 20 deg turn cap, so a press turns at
    most 10 × (2 FOV + 20) deg.
  - At most **3 losses of a target still alive**: out of range, out of the cone, too close, or a 2 m step. A death
    doesn't count, and neither does a target that left the actor list. Nobody has checked whether a corpse stays in
    `m_activatedActors` with `IsAlive` false. If corpses leave it, every kill reads "target gone", and counting those
    would end a fight after 3 kills (`8ee256b1`). The window and dump call these "lost while still alive".
  - Either cap stops the press with the reason and "let go and press again".
  - There is no "3 s without a kill" rule: it would end a normal long lock on one walking NPC, a regression for
    single targets.
- **Lost while calibrating** (the first press of a scene, about 0.1 to 0.2 s): the press stops as before. The gain
  isn't known yet, so there is nothing to track the next one with.
- **No target at the press** (auto switch on): the press waits instead of stopping with "no target". The first lock
  then goes through `LockTarget` as before (cached gain, or calibration).
- **Auto switch off:** exactly the v1 rule, including "stopped, no target" at the press.
- **Status and dump:**
  - "Auto switch: N targets locked this press, M switches (K lost while still alive)".
  - One line per switch: reason, time since the press, next lock time and "x s after the loss".
  - The trace's phase column shows "waiting".
  - The press-level timings stay for the first target ("from the press": lock, within 1 deg, on the head, soft start
    over). The "locked ... off the crosshair" line and the candidate count show the latest lock.

### 14.4 Lead (`StepLeadEstimate`, `StepTracking`)

Conventions: metres, seconds, world Z up; angles in degrees, yaw and pitch as the aim errors (section 3).

- **Velocity:**
  - Every frame `UpdateLockedTarget` already reads the target's foot position through `ReadLockedTarget`, so no new
    game call is needed.
  - The step since the last frame, over the time since the last frame, feeds an exponential filter (time constant
    0.08 s), clamped to 10 m/s.
  - Kept: one velocity, a sample count and a time. Values only, reset on every lock. A new press starts from a fresh
    run.
  - The lock frame adds nothing (zero time).
  - The lead is used once 4 samples are in.
- **Jump rule:** a step longer than 10 m/s × the frame time + 2 cm (teleport, animation snap) starts the estimate over
  at 0, and it is counted ("estimate restarted N times"). A step over 2 m is "target gone", as before (now a switch).
- **Turn fed forward, per frame:**
  - w = (error to head + v·t) − (error to head), with t = this frame's time capped at 1/30 s, as the lock speed is.
  - This is the head's direction from the current camera, not a difference of angles across frames, so it doesn't
    depend on our own turn.
  - The camera orbits 47, so turning it by 1 deg closes only ρ = 1 − (camera to 47) / (camera to head) deg of the
    error. w is divided by ρ, at most ×2. Without this the feed-forward fell short, and the dead zone switched 17 to 64
    times in 2.7 s at 165 fps (Lead 0.75 and 1).
  - w is scaled by the Lead slider. A non-finite w is set to 0.
- **Law:** v = k (e − g c + w) + w (was v = k (e − g c)). With Lead 0, w = 0 and the law is the old one exactly.
- **Dead zone:** inside the zone only w is sent, which is 0 without a lead, as before. A walking target then stays
  inside the zone instead of drifting out of it each cycle. Gating the lead off in the zone was worse: 22 to 127
  zone changes in 2.7 s at Lead 1.
- **Turned-away check:** unchanged (the feed-forward is not taken out). In the model, walk-then-stop, walk-then-reverse,
  run-then-stop and run-then-reverse at 1 to 3 frames of lag never tripped it or any other stop. Only the by-design
  total-turn stop fired, on the 10 m crossing runner.
- **Default Lead 1.** Lead 0.75 leaves the orbit-corrected feed-forward short, and the dead zone switches 10 to 57
  times in 2.7 s. At 1 it switches once.

### 14.5 Model numbers, old against new (`fight_model.py`, `exp2.py` to `exp5.py`, scratch, not committed)

All tables come from the as-built configuration: the lead runs in the dead zone and the turned-away check is
unchanged. An earlier run took the feed-forward out of that check; it gave identical numbers in every table.

**Single target, standing:** identical with Lead 0 and 1, since the velocity is 0. Miss 0.6 to 1.9 cm, same overshoot,
same dead-zone entries. With ±1 cm of noise a frame on the foot position: 1.4 / 2.4 cm (Lead 0) against 1.0 to 1.3 /
2.1 to 2.4 cm (Lead 1, mean / max).

**Walking and running target:**

| Target, lag 2 frames | Lead 0 (`4827dc27` law) | Lead 1 |
|---|---|---|
| Crossing 1.5 m/s, 10 m, 60 fps | 0.47 deg = 12.0 cm | 0.05 deg = 1.3 cm |
| Crossing 1.5 m/s, 10 m, 165 fps | 0.17 deg = 4.3 cm | 0.21 deg = 5.2 cm (inside the 6 cm restart, 1 dead-zone change) |
| Crossing 1.5 m/s, 30 m, 60 / 165 fps | 9.9 / 3.6 cm | 3.0 / 1.5 cm |
| Crossing 4 m/s, 10 m, 60 / 165 fps | 27.8 / 10.0 cm | 1.3 / 1.4 cm |
| Crossing 4 m/s, 30 m, 60 / 165 fps | 26.0 / 9.4 cm | 2.9 / 4.6 cm |
| Approaching 1.5 to 4 m/s | 3.3 to 4.6 cm | 0.9 to 1.6 cm |
| Time to within 1 deg | unchanged (36 to 167 ms), except the 60 fps 10 m runner: 1483 ms | 36 to 167 ms |

- At 165 fps and 10 m, a walking target is 1 cm worse with Lead 1 (5.2 against 4.3 cm). The error parks just inside
  the dead zone's 6 cm restart instead of chattering around it. Both are on the head.
- **Dead-zone changes** (walking, 2.7 s, lag 1 / 2 / 3): 0 / 0 / 0 for Lead 0, and 1 / 1 / 1 to 3 for Lead 1. The
  dead zone is not worse.
- **Overshoot:** standing targets are identical.
- **Sudden changes:**
  - A walker that stops or reverses: largest transient miss 6 to 18 cm with Lead 1, against 4.5 to 15 cm with
    Lead 0.
  - A runner that reverses at once (an 8 m/s change in one frame): 12 to 44 cm with Lead 1, against 12 to 35 cm with
    Lead 0.
  - No stops in any of these.

**Ten NPCs:** table in 14.1. One press instead of ten; on the head at the kill 88 to 90% at 60 fps (was 61 to 62%),
100% at 165 fps (was 94 to 96%).

### 14.6 Every code path where the game gets a value other than the user's (13.6, updated)

The detour is still the only place that changes a value the game gets, and it is unchanged. What the aimbot publishes
is what changed:

1. **Replace (hard lock):** as in 13.6. Publishes now go out from each lock to its loss: the first lock as before, then
   from every re-lock to the next loss or stop. Dead-zone frames may now carry a non-zero value (the lead's
   feed-forward), where before they carried 0.
2. **Add (hard lock off):** as in 13.6, with the same change for dead-zone frames.
3. **Clear race:** as in 13.5. It can now also happen at each loss (`LoseTarget` calls `ClearLookOutput`), one call at
   most.
4. **Waiting:** no publish, so the stamp is 0. The detour returns `Continue` and the game gets the user's own value.
   The same holds for the retarget delay and for a press waiting for its first target.

Nothing new writes game memory: no new hook, no new `AddBindings`, no new `Digital` action.

### 14.7 Cost per frame

From the code (no game run). Calls per game frame while right mouse is held:

| Phase | Before (`4827dc27`) | After |
|---|---|---|
| Tracking | `GetCurrentCamera` 1, `GetLocalPlayer` 1 + `QueryInterface` 1, `ReadLockedTarget`: up to 500 address compares, then `QueryInterface` 1 + `IsAlive` 1; `Digital` 3 to 4 (aim key, End, shoot, `eIAKBMAim` if the window is open); about 20 trig calls | Same calls. Lead: one more `ComputeAimError` (atan2, asin, sqrt) and the filter (a few multiplies, 2 sqrt). No new game call |
| Lock frame | One `CollectActors` pass: per entry `QueryInterface` 1, `IsAlive` 1 if within range; `ChooseTarget` (sqrt, length, atan2 per alive actor in range) | Same |
| Waiting, during the delay | (didn't exist) | Camera and player reads only |
| Waiting, looking for a target | (didn't exist: the press was stopped) | One lock-frame pass per frame until a lock: at most 500 `QueryInterface`, 500 `IsAlive`, `ChooseTarget`. The ESP makes the same pass every frame when it is on |

- Estimate: with 10 NPCs in range out of 100 to 300 activated actors, a search frame is roughly 10 to 40 µs, mostly the
  `QueryInterface` per entry. That is not measured.
- A tracking frame is a few µs.
- **Readout:** the window and dump show "Aimbot cost per frame: last / largest / average µs over N frames; actor
  passes; alive in range". It times `UpdateAimbot` with `steady_clock` (QueryPerformanceCounter on MSVC), from the
  start up to the status publish, which isn't included.
- The candidate scan is still one bounded pass over at most 500 entries.
- If the readout shows over 100 µs while searching with about 10 NPCs in range, the per-entry `QueryInterface` is the
  likely cost. It is the same call the ESP makes each frame.

### 14.8 Self-check

| Check | Result |
|---|---|
| Null check on every pointer | No new pointer is followed. `PickTarget` uses `CollectActors` and `ReadLockedTarget` as they were (player, camera, actor manager, each entry's interface pointer before `QueryInterface` / `IsAlive`). The lead uses only values from `UpdateLockedTarget` |
| Loops bounded | New loops: the switch list in the window and the dump, at most 10 (`m_SwitchCount` and the array size). The waiting search is `CollectActors` (≤ 500) and `ChooseTarget` (≤ the frame's count) |
| No pointers across frames | Kept between frames: the target id as a number (as before), `m_LostTime`, the lead's velocity, sample count and time, the switch log (string literals and floats). All values |
| No per-frame heap allocation | All new state is fixed size inside `AimbotRun` / `AimbotResult`. `std::format` (`DescribeNextLock`) runs only on the render thread and in the dump |
| Finite numbers | Lead: the step time must be > 0; the velocity is reset if not finite and clamped to 10 m/s; the turn fed forward is set to 0 if not finite; ρ NaN or ≤ 0.5 uses the ×2 cap. Sliders: `DrawClampedSlider` stores only finite, clamped values. The foot positions pass `IsFinite` and the 2 m step check before the lead sees them |
| Files touched | `Mods/AimAssist/Src/AimAssist.cpp`, `AimAssist.h` only |
| Writes to game memory | Unchanged: the two look names' return values in the existing detour, and the existing `AddBindings` call. `Digital` updates only our own and the game's existing actions' sequence members, as before |
| New game calls | None. `CollectActors` (`GetLocalPlayer`, `GetCurrentCamera`, `QueryInterface`, `IsAlive`) now also runs on waiting frames after the delay: the same calls, more often |
| OS input, online | None. Imports unchanged |
| Off by default | Aimbot still off. The new tickbox (on) and sliders do nothing while Aimbot is off. Nothing is saved |

### 14.9 Deviations

- **A press with no target waits when auto switch is on**, instead of "stopped, no target". The prompt asked for
  waiting after a loss. Doing the same at the press means a press that misses the cone isn't dead until the next
  press. It is the same state, with nothing sent and the mouse free. Auto switch off keeps the old rule.
- **Switch reasons include "too close" and "moved over 2 m in a frame"** besides died, vanished, range and cone. They
  were the v1 stops in the same family.
- **Per-press cap:** 10 targets and 3 losses of a live target. A target that left the actor list isn't counted. No
  time cap (see 14.3).
- **Re-lock hold:** 3 frames, not asked for (14.3).
- **The soft start is re-armed on every re-lock**, as the prompt says. With continuous fire it stays at 1 deg a frame
  for up to 1 s after each shot (recoil restart), as on a fresh press: 165 deg/s at 165 fps, 60 deg/s at 60 fps.
- **The lead runs inside the dead zone** and is divided by the orbit factor (14.4).
- **The total-turn cap is still a stop, not a switch reason.** A runner crossing at 10 m still ends the press after
  about 2.4 s, as before.
- **Trace:** no lead column. "added h v" includes the lead.

### 14.10 Edge cases (6.6)

| Case | What happens |
|---|---|
| Target dies the frame right mouse is released | `FindStopReason` runs first: "stopped: right mouse released" |
| Two targets die in one frame | Only the locked one matters. The other is dead, so it can't be picked |
| Next candidate behind the camera, or at the cone's edge | Behind: never a candidate (angle ≤ FOV). At the edge: picked and turned to as on a press, with the cone check at 2x FOV |
| Actor array shrinks while locked | `ReadLockedTarget` loops to the current size. Target not found: "target gone", then a switch (not counted toward the 3-loss cap) |
| Scene unload mid-switch | The hook clears the output. Next frame: "stopped: scene cleared" (Waiting is active, so the immediate stops apply) |
| User moves the mouse during the delay | The view follows it (nothing published). On the re-lock the hard lock takes over again, with the 3-frame hold |
| Ten candidates in the cone | One pass. Smallest angle wins, ties go to the nearer |
| No candidate for several seconds | Waiting, nothing sent, one bounded pass a frame. Release or End ends it |
| Lead fed a teleport | Over 2 m: target gone, then a switch. Under 2 m but over 10 m/s: the estimate starts over at 0 and waits 4 samples |
| Toggle off or End during the delay | "stopped: Aimbot unticked" / "stopped: panic key (End)". Output already clear |
| 10th target dies | "stopped: target died" with "auto switch: 10 targets in this press, let go and press again" |

### 14.11 Untested

- Nothing ran in the game. Every number is the scratch model's.
- Whether `IsAlive()` goes false at the moment of the kill. If it goes false late, the switch comes late.
- Whether an NPC's root (foot) position moves smoothly enough for the lead. The model had smooth paths plus ±1 to 3 cm
  noise per frame. Real animation root motion, combat dodges and ragdoll were not modelled.
- The search cost with a real actor list (readout added).
- What being shot does to 47's camera, and whether it trips the cache-dropping stops (14.1, point 4).
- With no line of sight, it picks NPCs behind walls and civilians, and so will auto switch. In a crowd the next target
  can be a civilian or someone behind cover. Known limitation, not addressed here.
- The 3-frame hold assumes at most 3 frames of lag.
- The model's release-to-press time, sweep speed and 0.4 s kills are assumptions.

### 14.12 Least sure

**The lead on real NPC motion.**

- It rests on the actor root moving like the head, and on a smooth velocity.
- If combat animations move the root in steps, or the head moves without the root (the "head a bit forward" the user
  saw), the feed-forward adds error instead of removing it. A reversal already gave 12 to 44 cm transients in the
  model.
- **Test:** F5.
- **Fallback:** Lead 0 is exactly the old law.

### 14.13 In-game test script: fight tracking

- Offline, single-player, a Hitman 1 mission with several NPCs, mouse.
- **Install is not part of this:** the user copies the DLL as in section 9, from the worktree path above.
- First run section 11 step 0 (nothing ticked: aim and fire as usual), step 1 (look names and u_ref), and 13.10 H2,
  H4, H5 (cached lock, release and End give the mouse back).
- Defaults: Strength 0.4, Lock speed 720, FOV 15, Hard lock, **Auto switch on, Retarget delay 0.15, Lead 1**.
- After every step: Insert, then **Dump aimbot result to log**.

- **F1. One NPC (regression).** Lock on a standing NPC, hold 2 s, let go.
  - Expect: as before. The x is on the head, the mouse is back at once on release, and "Auto switch: 1 targets
    locked, 0 switches".
- **F2. Kill the locked NPC with others nearby.** Two or three NPCs within about 15 deg of each other. Lock on one,
  keep holding right mouse and shoot it.
  - Expect: about 0.15 s after the kill the view turns to the next nearest the crosshair, with no release.
  - The dump: "switch 1: target died at ... s, next lock at ... (0.15x s after the loss)".
- **F3. Kill the last NPC in view.** One NPC in the cone, others outside it. Kill it, keep holding.
  - Expect: "waiting, no target yet, your mouse is free". The view follows your mouse.
  - Turn toward another NPC: it locks as soon as that NPC is inside the cone.
- **F4. A group of 3 to 5.** Hold right mouse and fire at each target until all are down.
  - Expect: one press. The dump lists each switch.
  - Note how many times you had to let go, and any "stopped: ..." line.
- **F5. Walking NPC, Lead 0 against Lead 1.**
  - Follow an NPC walking across at about 10 m, once with Lead 0 and once with Lead 1 (set between presses).
  - Expect: at Lead 1 the x stays centred on the head. At Lead 0 it trails, more visibly at a low frame rate.
  - The dump: "lead: target speed" about 1 to 2 m/s, and "estimate restarted" small.
  - If Lead 1 is jumpier than Lead 0, report both dumps (14.12).
- **F6. End mid-switch.** Kill the locked NPC, then press End during the short pause.
  - Expect: "stopped: panic key (End)", Aimbot unticked, the mouse yours. No lock follows.
- **F7. Auto switch off.** Untick it and repeat F2.
  - Expect: "stopped: target died", with no jump to another (the old behaviour). Tick it again.
- **F8. Release during the pause.** Kill, then let go during the pause.
  - Expect: "stopped: right mouse released", no lock.
- **F9. A real fight.** Start one (guards shooting back) and hold right mouse.
  - The dump holds only the last press, and the next press overwrites it. A stopped status stays until the next
    press.
  - So after any stop you didn't cause: let go, press Esc, then Insert, then **Dump aimbot result to log**, before
    you press again.
  - Note every "stopped: ..." reason and whether the next press twitched (the cache note says "dropped: ...").
  - That answers 14.1 point 4: does being shot trip a stop?
  - The trace keeps only the first 512 frames of a press: about 3 s at 165 fps, 8.5 s at 60 fps.
- **F10. Cost.** In F4 or F9, note "Aimbot cost per frame" (last, largest, average µs) and the frame rate with
  Aimbot ticked and unticked.

What to paste back for each step (`[AimAssist]` lines of the dump):

- status;
- settings;
- auto switch and each switch line;
- lead;
- aimbot cost;
- from the press;
- gain used and cache note;
- the trace, for F2, F5 and F9.

| You see | Meaning |
|---|---|
| F2: no switch after the kill, status "tracking" on the corpse | `IsAlive` stays true after death. Report the dump |
| F2 / F4: the switch reason after each kill is "target gone (no longer in the actor list)" instead of "target died" | Corpses leave the actor list. It still switches, and the cap ignores it. Report it: it answers an open question |
| F2: switch to an NPC far off the crosshair | Expected only if none is nearer the crosshair inside the cone (no line of sight: it can be behind a wall) |
| "turned the wrong way at the start" or "gain no longer fits" right after a switch | The 3-frame hold is too short for the real lag. Report the dump and trace |
| F5: Lead 1 jumpier than Lead 0 | Root motion isn't smooth (14.12). Use Lead 0 and report |
| "stopped: total turn over 2x FOV + 20" while following a runner | By design, per target |
| Cost "largest" over about 100 µs | Report it with the actor count |

**Pass:**

- F1 and section 11 step 0 as before.
- F2 and F4: one press for several kills.
- F3, F6 and F8: the mouse is yours at once.
- F7 behaves like the old build.
- F9 dump returned.

## 15. Head bone

Date: 2026-12-17. Prompt: `docs/handoff-prompts/agent-1-head-bone-aim.md`. SDK worktree
`C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone`, branch `headbone` off `aimtune` at `8ee256b1`.

- Commits `8ee256b1..98b194cb`: 4 commits, signed, local only, not pushed, not installed.
- Every commit built with `BUILD OK` and no `warning C`. The only warnings in the log are the SDK's own Rust
  `binrw` future-incompatibility notes.
- Diff: `Mods/AimAssist/Src/` only. Two new files: `BoneRead.h` (98 lines) and `BoneRead.cpp` (632). Changes to
  `AimAssist.cpp` (+322 −12) and `AimAssist.h` (+51).
- DLL: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone\_build\x64-Release\Mods\AimAssist\AimAssist.dll`.
- `dumpbin /imports`: `ZHMModSDK.dll` and `kernel32.dll` only, the same set as the `aimtune` build. The new kernel32
  functions are `K32QueryWorkingSetEx` and `GetModuleHandleW`.
- Checked before writing code: the installed `HITMAN3.exe` SHA-256 `2856380E…4F8F` and PE timestamp `0x6B128685`
  match the prompt. C: had 25 GB free at the start and 19 GB after the worktree's first full build.
- Setup: the new worktree had no submodules. `git submodule update --init` fetched them from GitHub. The URLs in
  `.gitmodules` were not touched.
- Nothing ran in the game.

Off-game evidence, committed in this repo under `tools/headbone/`:

- `bone_read_test.cpp` and `build_test.bat`: compile the shipped `BoneRead.cpp` against synthetic game memory, laid out
  as in the research, with fake vtables at base + RVA and a fake PE header. Output: `bone_read_test_output.txt`.
- `hb_model.py` and `hb_asbuilt.py`: the tracking law of `StepTracking`, with the dead zone, the oscillation counter and
  the turned-away counter, fed by a head point from bone reads. Outputs: `*_output.txt`.

### 15.1 What was ported, and why

From `Mods/BoneProbe/Src/BoneProbe.cpp` on `bonememprobe3` (`ebfcb510`), the read path the user saw line up in game:

- the cheap page check (`K32QueryWorkingSetEx`, `VirtualQuery` only for a page outside the working set);
- the chain and its four vtable checks;
- the busy flag and torn guard;
- the map lookup (`RigIndexOf` / `LookUpRigIndex`, FNV-1a, capped chain);
- the parent walk on local copies, stopping at `parent <= 0` and capped at n steps;
- the conjugate rotation (`RotConj`, with the same `static_assert`s);
- `IsSaneEntry` (finite values, quaternion length within 0.05 of 1);
- the actor `m_mTransform` row-vector world transform.

Left out:

- `GetBoneID` (head = 7 and pelvis = 1 are constants);
- rig2global (the sanity tests replace it);
- the plain rotation;
- lines 9b and 10;
- the overlay, the dump and the timing UI.

**Probe review findings checked** (`docs/reviews/bone-probe-v2.md`):

- V1 (the world tests can't see a wrong yaw or translation of `m_mTransform`): still true of the box test here. What
  covers it is the user's skeleton overlay on bonememprobe3 lining up in game, not a check in the code.
- V2 (a chest or neck bone passing as the head): the torso test (pelvis to head 0.40 to 0.90 m) rejects spine and
  chest bones. A neck bone, about 0.1 m short of the head, would still pass.
- V4 (an identity rig passing line 6): rig2global is not used. The identity test and the chain-reaches-pelvis test
  stand in for it.
- V8 (`m_mTransform` can be a frame stale when the dirty bit is set): not handled. The reader takes the same raw
  matrix as the probe, so on a moving NPC the joint can trail by one frame of motion (about 2.5 cm at 1.5 m/s, 60 fps).
  Listed in 15.9.
- V3, V5, V6, V7, V9, V10, V11: probe-only (line grading, GetBoneID, the overlay and UI cost). Nothing carried over.

**Busy and torn in game:** the probe log (`docs/logs/2026-12-17-boneprobe-ZHMModLoader.log`) shows busy 0 and torn 0
over 1,340 and 203 frames on two NPCs, and two 3 s records with 92 and 80 good frames and 0 failed. So the 50% and
80% failure rows in 15.4 are stress cases, not the expected case.

**What changed from the probe, for cost.** The probe reads field by field, which is about 30 or more page checks per
NPC, each one a syscall. `BoneReader::Read` instead copies each object once as a block and picks the fields out of the
copy:

| Read | Bytes | Gives |
|---|---|---|
| `[actor+0x90]` | 8 | the IMorphemeEntity interface |
| entity `[0, 0x158)` | 344 | entity vtable `+0`, interface vtable `+0x88`, `bd` `+0xE0`, network `+0x150` |
| network `[0, 0x20)` | 32 | vtable, `X` `+0x18` |
| `bd` `[0, 0x148)` | 328 | vtable, parent begin/end `+0x78/+0x80`, count `+0xB0`, map header `+0x128..+0x148` |
| `X` `[0x10C, 0x120)` | 20 | busy flag, array begin, end |
| pose (bulk) | n × 32 | entries `[0, n)` |
| parents (bulk) | n × 4 | `[0, n)` |
| bucket + node(s) for ID 7 and ID 1 | 4 + 12 per step | rig indices of head and pelvis |
| torn recheck: head chain entries, `[net+0x18]`, the X block again | 32 each, 8, 20 | see 15.2 |

Pages checked earlier in the same call are remembered (up to 24), so the recheck and the second lookup cost no
syscall. Measured in the harness: **26 checked copies and 9 page queries per NPC, 0 `VirtualQuery`, about 4 µs per
read.**

### 15.2 The chain and the checks, in order

`BoneRead.cpp`, `BoneReader::Read` (`:388`), inside `ReadGuarded` (`__try/__except` at `:613`). Every failure returns
a `BoneFail` reason, which is counted.

1. **Build gate:** `Init` reads the PE timestamp once through a checked read (`OnEngineInitialized`, `AimAssist.cpp:1882`).
   Any value but `0x6B128685` means every read returns `wrong game build`. The log line at init says which build was
   found.
2. Actor address 0: `null pointer`. Any address outside the user range, or a page not committed and readable:
   `unreadable memory`. The interface pointer 0: `null pointer`.
3. Entity vtable == base + `0x1F3EC80` **and** the vtable at entity + `0x88` == base + `0x1F3EBB8`. Then network vtable
   == base + `0x1F37370` and `bd` vtable == base + `0x1F12268`. Otherwise `vtable mismatch`. `bd`, network or `X` 0:
   `null pointer`.
4. Busy flag `[X+0x10C] == 1`: `pose busy`, with no copy.
5. Array begin 0: `null pointer`. Otherwise `bone count mismatch` unless `end > begin`, `(end − begin) % 32 == 0`,
   `(end − begin) / 32 == [bd+0xB0]`, and n is in 20..400.
6. Pose `[0, n)` in one copy into the fixed 400-entry member buffer.
7. Parent begin 0: `null pointer`. Fewer than n entries, or misaligned: `parent table too small`. Then `[0, n)` in one
   copy into a fixed 400-entry buffer.
8. Map header (from the `bd` block): count 1..4096, buckets 1..65536, both pointers non-null, else `bone map empty or
   bad`.
9. Lookups:
   - ID 7, then ID 1. The bucket is `FNV1a(id) % bucketCount`. Division by zero can't happen: the bucket count is
     checked non-zero at `:503`, and again inside `LookUp` at `:349`.
   - Chain at most 64 steps, node index at most 65536, else `bone map empty or bad`.
   - Value must be in `1..n−1`, else `head ID missing` / `pelvis ID missing`. A miss gives the same reasons.
   - The game's own lookup at `0x10FD0B0` is never called.
10. Model positions, on the copies only (conventions in the comment above the maths, `BoneRead.cpp` "Maths"):
    - Head: walk from `map[7]` up. Every visited bone must pass `IsSaneEntry`, have a parent `< n`, and stay within
      n steps; otherwise `bad bone on the chain`.
    - The walk must pass `map[1]`, else `chain does not reach pelvis`.
    - Pelvis: the same walk from `map[1]`.
    - Non-finite results: `not finite`.
11. Sanity tests (15.3). Failures: `implausible offset`, `identity or empty rig`, `implausible height`, `not finite`.
12. **Torn guard, two parts.** Both run after the maths, so the window between the copy and the recheck is as wide as
    possible:
    - The entries of the head's chain (which contains the pelvis's chain) are read again one by one and must be
      byte-equal to the copy.
    - Then the probe's check: `[net+0x18]` is still `X`, the busy flag is not 1, and begin and end are unchanged.
    - Either failing: `pose torn`.
    - Why the first part was added: the probe's check alone misses a complete write (flag 0, 1, 0) that happens during
      the copy.
13. Only then is the world head returned. Nothing is kept: the buffers are overwritten on the next call, and no
    pointer is stored.

**Torn stress (harness, 2 s each).** A second thread rewrites the head chain between two valid poses whose heads are
0.39 m apart.

| Writer | Exact | Mixed accepted | Torn | Busy |
|---|---|---|---|---|
| Whole pose every 200 µs, busy flag set during every write (as the game spins on it) | 487,225 | **0** | 3,875 | 1,632 |
| Same, but 1 write in 4 without the flag | 517,455 | 2 | 3,808 | 1,101 |
| Every 20 µs, 1 in 4 unflagged | 458,032 | 3 | 33,923 | 10,516 |
| Back to back (68 M writes in 2 s), 1 in 4 unflagged | 875 | 1,598 | 437,922 | 152,348 |

The rows with mixed heads need an **unflagged** write in which the writer thread is preempted mid-write. The copy and
the recheck then see the same frozen mix. With the flag set, the final busy check catches it.

- The game writes the pose once per frame (6 ms or more) and sets the flag (research `0xFE50C2`), so the first row is
  the realistic one.
- If a tear were missed in game anyway, the head would mix two consecutive animation frames, a few cm apart at a run.
  It would not be garbage: the sanity tests run on the same copy.

### 15.3 Sanity bounds and why

All must pass, else the read is rejected (`BoneRead.cpp:62-78`). Model space: metres, Z up, origin at the actor's root.

| Test | Bound | Why |
|---|---|---|
| Model head and pelvis | finite, `< 10 m` from the origin | The prompt's bound. A character is under 3 m |
| Not identity or empty | not every bone `[1, n)` within 0.1 mm of the origin; head and pelvis at least 1 cm apart | Prompt test 5 |
| Head vs pelvis height | `head.z > pelvis.z − 0.10 m` | **Deviation**, see 15.8. Rejects a flipped or garbage pose. A strict `>` would reject an NPC lying flat, which the prompt says must pass. The 0.10 is a guess; no lying NPC was measured |
| Pelvis to head, 3D | 0.40 to 0.90 m | The probe's band was 0.45 to 0.85: sitting height 0.80 to 0.98, less about 0.12 to 0.18 from crown to head joint and 0.08 to 0.12 from seat to pelvis joint. The research's standing NPC had a pelvis at 0.94 and a chain of about 0.6. Widened 5 cm each side because this test rejects. It holds in any posture: a bent spine changes the direction, not much the length. A spine or chest bone (0.2 to 0.4 m) fails it. A guess for seated, crouched and lying NPCs, as none were measured |
| World matrix | all 12 values finite | — |
| World head vs the foot (`m_mTransform.Trans`) | horizontal `< 1.2 m`; height `0.05 to 2.2 m` | The prompt's box, but with **0.05** instead of about 0.2 at the bottom: an NPC lying flat has its head joint about 0.1 m above the floor. Standing is about 1.6 and seated about 1.2 (probe bands), crouched lower. 2.2 is a tall NPC plus margin. A bone array in another space, or a scaled or tilted matrix, lands outside (harness: matrix ×3 → `implausible offset`) |

Harness values for the synthetic rigs: standing 1.49 m above the foot, seated 1.05, lying flat 0.22. All pass, with
the conjugate result exact to 1e-7. The plain rotation would put the head 0.14 m away.

### 15.4 How the fallback and the held frames work

**Candidates** (`ChooseTarget`, `AimAssist.cpp:991`). Runs at the press's lock and on every search frame while waiting:

1. **Prefilter:** the old rule on foot + head height (range, too close, cone), widened by 0.6 m:
   - the "too close" margin drops by 0.6 m;
   - the cone grows by `atan(0.6 / distance to the point)`: 3.4° at 10 m, 11.3° at 3 m, 18° at 1.8 m.
   - So a seated NPC's joint, about 0.5 m under that point, is still considered.
2. Partial sort by angle. The **16** nearest the crosshair get a bone read (`c_BoneReadsPerFrame`). The rest are
   counted as `not read (over 16 bone reads this frame)` and keep foot + head height.
3. Each candidate's head point is the joint plus the offset up, or foot + head height when its read failed.
4. **The old rule, unchanged, on that point:** range (from the foot, as before), too close, inside the FOV cone,
   smallest angle, a tie within 0.1° goes to the nearer.

With "Use head bone" off, the slack is 0, no read happens, and the array order is kept, so it is exactly the old
rule. With every read failing, every point is the old point and the old rule runs on it. The wider prefilter then
only lets through actors that the exact check rejects.

**Locked target** (`ResolveLockedHead`, `AimAssist.cpp:3627`). Called every frame by `UpdateLockedTarget` after the
alive check, the 2 m step check and the lead:

- **Read works:** aim at joint + offset up. The joint minus the foot is stored as a vector (values only).
- **Read fails, after a good one:** the stored vector is added to *this* frame's foot, so a walking target keeps it
  in place, for at most **3** frames ("bone (held)").
- **Then, or with no good read since the lock:** foot + head height ("fallback (reason)").
- **Back to the joint** after a fallback only after **4 good reads in a row**. Until then the status reads "fallback,
  back to the bone after 4 good reads in a row (n so far)".
- **Ramp:** a change between the joint and foot + head height moves the aimed point at most **3 m/s**, with the frame
  time capped at 1/30 s, instead of jumping. Joint-to-joint motion is followed as read.
- Every lock and re-lock (`PickTarget`) clears all of this, and the fail history. The one exception: if the picked
  candidate's bone read in `ChooseTarget` worked, that joint seeds the hold. A failed read on the same frame's tracking
  step then reads "bone (held)" rather than starting on the fallback point and needing 4 good reads.

Why the last two items: in the model, a seated NPC with the joint 0.5 m under foot + head height, and reads failing
at random, switched between the two points every few frames with a plain switch. That tripped the oscillation stop,
which drops the cached gain:

| Seated NPC, 2 frames lag | Plain switch (hold 3) | As built (hold 3, back after 4, 3 m/s ramp) |
|---|---|---|
| 20% of reads fail | 0 stops in 10 s | 0, at most 1 to 2 sign changes in 16 frames |
| 50% fail | 1.7 to 4.2 stops per 10 s | **0**, at most 3 sign changes (stop at 4), turned-away run at most 1 (stop at 6); 51% of frames on the fallback point |
| 80% fail | 12.5 to 41 stops per 10 s | **0**; 99% on the fallback point |
| 95% fail | 2.5 to 9 stops per 10 s | **0**; 100% on the fallback point |

These rows are 3 and 10 m at 60 and 165 fps, 10 seeds each. A walking NPC at 1.5 m/s gives the same picture: 0 stops,
at most 3 sign changes, turned-away run at most 2. In the "as built" column, the % is the share of frames on the
fallback point.

The cost of the ramp on a *real* fast move is avoided by not ramping joint-to-joint motion. Had every motion been
limited to 3 m/s, a 0.5 m duck in 0.1 s would trail by 20 cm.

**Lead: kept on the foot.** The model (`hb_model.py`, part A) compared velocity from the foot against velocity from the
head joint, with the joint as the aim point. The walker had a root at 1.5 or 4 m/s, a head bob of ±2.5 cm at 1.9 Hz,
sway of ±2 cm and lean of ±3 cm:

| Walker | Foot velocity (mean / max miss) | Head velocity |
|---|---|---|
| 10 m, 1.5 m/s, 60 fps, lag 2 | 2.6 / 4.7 cm | 2.0 / 3.4 cm |
| 10 m, 1.5 m/s, 165 fps, lag 2 | 2.5 / 5.0 cm | **4.8 / 5.6 cm** |
| 5 m, 1.5 m/s, 165 fps, lag 2 | 1.8 / 5.1 cm, 31 dead-zone changes | 2.2 / 3.3 cm, 3 changes |
| 10 m, 4 m/s, 60 fps, lag 2 | 2.6 / 6.7 cm | 3.3 / 6.8 cm |

- The differences are within about 2 cm either way, and one case is clearly worse with the head.
- A head-based velocity would also see every bone ↔ fallback change as a jump: the lead's 10 m/s jump rule restarts it.
- So it stays on the foot. Where the head leans without the root, the error term already aims at the joint; only the
  feed-forward ignores the lean.

### 15.5 Every call site changed

| Site | Before | Now |
|---|---|---|
| `ChooseTarget` `:991`, NPC heads `:1010`, `:1037` | `HeadPosition(foot, h)` | Prefilter on `HeadPosition`, then bone reads for up to 16, then the old rule on each head point |
| `ChooseTarget` `:996`, 47's own head | `HeadPosition(PlayerFoot, h)` | unchanged |
| `UpdateLockedTarget` `:3967` | `HeadPosition(target foot, h)` | `ResolveLockedHead(foot, world, seconds)` |
| `CheckCamera` `:3789`, `UpdateLockedTarget` `:3971`, 47's own head | `HeadPosition(PlayerFoot, h)` | unchanged |
| `UpdateActorTypeCheck` `:2482` (opt-in, every frame while the window is open) | `ChooseTarget` | `ChooseTarget` with no reader: foot + head height, as before. It can name a different actor than a bone-based pick |
| `CollectActors` `:1497`, `ReadLockedTarget` `:1130` | foot | foot and the whole `m_mTransform` (a copy, values only) |
| `PickTarget` `:3536` | — | the bone pass, its fail counts, and clearing the hold, ramp and history on every lock. The picked candidate's good joint (from `ChooseTarget`, same frame) seeds the hold |
| `UpdateAimbot` `:3264`, `:3323` | — | `BeginFrame` (counters, `VirtualQuery` budget), then reads, page queries and µs per frame into the result |
| `StartAimbot` `:3391` | 9 settings | plus "Use head bone" and "Aim offset up", and the build gate state for the window |
| `OnEngineInitialized` `:1873` | — | `BoneReader::Init` and one log line |
| Lead (`StepLeadEstimate`), the 2 m step, the stops, `DrawAimbotMarker` | — | unchanged. The x follows `m_Status.m_Head`, which is now the resolved point |

Controls (AIMBOT window, under Head height):

- **Use head bone**: on by default, never saved (nothing is).
- **Aim offset up (m)**: −0.05 to 0.20, default 0.06. The window says the default is a guess and to tune it on a seated
  NPC.
- Both are read once per press, like every other setting.

Status and dump add three lines:

- **Head point:** source (bone / bone held / fallback with the reason / waiting for 4 good reads), the joint's and the
  aimed point's height above the foot.
- **Fail counts:** failed reads in the last N frames on this target (N ≤ 32), plus this press's counts by reason, for
  the locked target and for the candidates.
- **Bone cost:** reads and page queries last frame, most reads in a frame, µs last and largest, `VirtualQuery` calls
  this press, and the PE timestamp with "right build" or "WRONG build".

### 15.6 Cost per frame

From the harness, on this machine, with synthetic memory that is all resident. Each NPC sits in its own 64 KB region,
so no pages are shared.

| NPCs in range | Search frame (lock, or waiting for a target) | Tracking frame |
|---|---|---|
| 10 | 11 reads (10 + the lock frame's locked read): **44 µs** average, 177 µs worst | 1 read: **4 µs**, worst 21 µs |
| 30 | 17 reads (16 + 1): **68 µs** average, 172 µs worst | 1 read: **4 µs**, worst 17 µs |

- **Per read:** 26 checked copies, 9 `K32QueryWorkingSetEx` calls, 0 `VirtualQuery`.
- **Waiting with no target in the cone:** one search a frame, but only NPCs inside the widened cone are read (at most
  16). Otherwise it is the old pass.
- **`VirtualQuery`:** at most 1 per frame (`c_VirtualQueryBudget`). A second page outside the working set in the same
  frame fails that read with `unreadable memory`, which falls back. Harness: two cold pages in one frame, 1 call.
- **In game:** cache misses on real game memory will add to the 4 µs. The window and the dump show the real numbers
  (15.5).

### 15.7 Self-check

| Check | Result |
|---|---|
| Null check on every pointer | Actor address, interface, `bd`, network, `X`, array begin, parent begin, map buckets and nodes: each checked against 0 before use. Every address also goes through `CheckPages` (user range, committed, readable, no guard or no-cache) before the copy. The `__try/__except` wrapper is the backstop |
| Loops bounded | Page loop ≤ 17 pages; memo ≤ 24; map chain ≤ 64 steps; parent walk ≤ n ≤ 400 steps; torn recheck ≤ n + 1; identity scan < n; candidate prefilter ≤ 500; reads ≤ 16 per pass; fail-count formatting over the fixed enum |
| No pointers kept across frames | `BoneReader` keeps the module base, the PE timestamp, counters, a page memo cleared at each call, and fixed buffers that are overwritten each call. The aimbot keeps vectors (the held joint offset and the aimed offset), counts and enum values. `m_TargetId` is still only a number: `BoneReader` uses it for checked reads only |
| No allocation in per-frame code | Pose (12.8 KB) and parents (1.6 KB) are fixed members. Blocks and the prefilter list (500 × 8 bytes) are on the stack. `std::format` runs only on the render thread and in the dump |
| Finite checks | Every quaternion and position on the chain (`IsSaneEntry`), the model head and pelvis, the world matrix, the world head. The ramp clamps the frame time to 0 to 1/30 s and divides only by a length greater than the limit |
| Files touched | `Mods/AimAssist/Src/{AimAssist.cpp, AimAssist.h, BoneRead.cpp, BoneRead.h}`. Notes: this section, plus `tools/headbone/` in this repo |
| No writes to game memory | None. The reader only `memcpy`s out of game memory into its own buffers |
| No new game calls | None. New calls are Windows APIs on our own process (`K32QueryWorkingSetEx`, `VirtualQuery` within the budget, `GetModuleHandleW`, `GetCurrentProcess`) |
| `0x10FD0B0` never called | Yes. The map lookup is our own checked reads. `GetBoneID` is not called either |
| Division by `bucketCount` guarded | Yes. Checked in 1..65536 at `BoneRead.cpp:503`, and `LookUp` returns early on 0 at `:349` |
| Build gate | PE timestamp read once at init. Harness: `0x6B128686` → `wrong game build` |
| Offline | Nothing touches network or online features |

### 15.8 Deviations

1. **About 9 page checks and 26 copies per NPC**, not "about 6 checked reads and 2 bulk copies".
   - Each object is read once as a block (15.1). 17 of the 26 copies land on pages already checked in that call, so
     they cost no syscall.
   - The remaining checks are one per distinct object: actor, entity, network, `bd`, `X`, pose, parents, buckets,
     nodes.
2. **Lying NPCs:**
   - the head may be up to 0.10 m below the pelvis, not strictly above it;
   - the world height floor is 0.05 m, not about 0.2.
   - A literal reading would reject every NPC lying flat, which the prompt says must pass.
3. **Torn guard extended:** the head chain's entries are read again and compared byte for byte (15.2).
4. **The `VirtualQuery` fallback** for a page outside the working set is capped at 1 a frame. Past the cap the read
   fails as `unreadable memory`.
5. **Switching rules beyond the prompt's "hold 3 frames, then fall back":**
   - the hold and the fallback are as asked;
   - added: the joint is used again only after 4 good reads in a row, and a joint ↔ fallback change ramps at 3 m/s.
   - The model showed the plain switch dropping the gain cache through the oscillation stop (15.4).
6. **More fail reasons than listed:** `unreadable memory`, `bone map empty or bad`, `pelvis ID missing`, `bad bone on
   the chain`, `identity or empty rig`, `not read (over 16 bone reads this frame)` and `head bone off`.
7. **The opt-in actor type check stays on foot + head height**, so it adds no reads outside the timed path.
8. **Tickbox and slider apply from the next press**, like every other setting.
   - "Flip the tickbox mid-lock" can't be done in the game: clicking the window gives the SDK panel focus, and focus
     stops the press.
   - The test script flips it between presses.
9. **Not ported:** the rig2global cross-check (probe line 6). The prompt itself calls it weak (`map[7] == 7` on some
   rigs), and the sanity tests do its job.
10. **A wrong build also logs one line at init**, so the build-gate result is in the log before any press.

### 15.9 Untested

- **Nothing ran in the game.** Every number here is from the harness or the model.
- Whether the actor `m_mTransform` is the right frame for NPCs other than the one the probe's overlay showed: seated
  NPCs especially, and NPCs on furniture or in scripted animations.
- The seated, crouched and lying head heights and torso lengths against the bounds (15.3). These are guesses.
- How often reads come back `pose busy` or `pose torn` in game, and whether the game always sets the busy flag while
  writing.
- Whether the pages are in the working set (the `VirtualQuery` count in the readout), and the real µs on game memory.
- Ragdolled, knocked-out and cutscene NPCs:
  - the network array may not hold the physics pose;
  - the box test rejects far-off values, but a stale pose near the body would pass and be aimed at.
- Far or culled NPCs: whether their arrays are stale. They pass if they still look like a body.
- Other rigs and outfits (the "identity rig" the probe mentions). The map lookup handles a different index, and the
  tests catch nonsense.
- The `fault (caught)` path. It can't be provoked off-game without a race; the harness covers reserved, freed, guard
  and kernel addresses (all `unreadable memory`, no fault, guard flag left set).
- The 0.06 m offset, and whether the "head" joint sits at the base of the skull.
- `m_mTransform` read raw (probe review V8): one frame stale when the game has it marked dirty.
- Whether the bone switching rules (15.4) feel right. The model assumed independent random failures, while real
  failures may come in bursts.

### 15.10 Least sure

**The seated NPC: does its head joint pass the sanity tests in the actor's frame?** The user's main complaint is the
seated NPC.

- The overlay was confirmed on one NPC. If a seated NPC's `m_mTransform` is not at the floor below it (for example at
  the chair, or rotated with it), the world height or horizontal test rejects the joint. The NPC then falls back to
  foot + 1.65 m, and the x sits too high exactly as before.
- Second: if reads fail far more often in game than the probe log showed (0 busy, 0 torn), the "back after 4 good
  reads" rule keeps the x on the old point most of the time (51% at 50% failed reads, 99% at 80%). The dump's fail
  counts show it.
- **Test H2** answers it: the window names the reason (`implausible offset` / `implausible height`), with the joint's
  height above the foot.

### 15.11 In-game test script: head bone

- Offline, single-player, a Hitman 1 mission (Paris or Sapienza: both have seated and walking NPCs). Mouse.
- **Install is not part of this.** The user copies the DLL as in section 9, from
  `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone\_build\x64-Release\Mods\AimAssist\AimAssist.dll`.
- **First check the log** for `[AimAssist] head bone: HITMAN3.exe PE timestamp 0x6B128685, the build the bone offsets
  are for`. Anything else: stop and paste it.
- Defaults: everything from 14.13, plus **Use head bone on, Aim offset up 0.06**.
- After every step: Insert, then **Dump aimbot result to log**.

- **H0. Frame rate.** Open the AIMBOT window and note the fps standing in a crowd. Tick Aimbot, close the panel, then
  hold right mouse on nobody and on someone for 5 s each. Reopen the window.
  - Expect the same fps as without the mod.
  - The "Head bone reads" line: about 1 read a frame while tracking. At most 17 on a lock or search frame. µs largest
    under about 200. `VirtualQuery` 0.
- **H1. Standing NPC, bone on and off.** Lock on a standing NPC about 10 m away, hold 2 s.
  - Expect the x on the head, "Head point: bone, head joint about 1.5 to 1.7 m above the foot".
  - Then untick Use head bone, close the panel and press again. "Head point: fallback (head bone off)", the old x
    height.
  - Note which x sits better on the head. Tick the box again.
- **H2. The seated NPC (main test).** Lock on the seated NPC from your last test.
  - Expect the x on the head, not above it. "bone, head joint about 1.0 to 1.3 m above the foot".
  - If the x sits on the neck or the chin, raise Aim offset up between presses (0.08, 0.10, 0.12). If it sits above
    the head, lower it. Note the value that looks centred.
  - If it reads "fallback (reason)", paste the dump. This is the 15.10 risk.
- **H3. Walking NPC.** Follow one walking across at about 10 m for 3 s.
  - Expect the x to stay on the head through the walk and when it turns its head.
  - The dump: "fails: 0 of the last 32" or close to it.
- **H4. Crouched or lying NPC, if you can make one** (a guard searching low, a knocked-out body is not a target).
  - Expect "bone" with a low height, or "fallback (implausible height / offset)". Either way, no crash and no shaking.
- **H5. A group of 3 to 5.** Lock and fire through them as in F4.
  - Expect every lock on a head. "Candidates:" lists the reasons, mostly "ok".
  - Note the largest µs in "Head bone reads".
- **H6. Tickbox between presses.** Lock on a seated NPC with the box on, let go. Untick it, close the panel, lock
  again, let go. Tick it again.
  - Expect the x to move from the head to the old height above it, and back. (It can't be flipped while locked: the
    panel's focus stops the press.)
- **H7. Fallback behaviour.** In any step, note whether the status ever reads "bone (held ...)" or "fallback, back to
  the bone after 4 good reads", and whether the x jumped or glided.

What to paste back (the `[AimAssist]` lines of each dump):

- the init line with the PE timestamp;
- status and settings;
- head point;
- head bone fails;
- head bone reads;
- aimbot cost;
- the trace for H2 and H3;
- for H2, the offset you settled on.

| You see | Meaning |
|---|---|
| "WRONG build" in the reads line | The exe changed. Everything falls back, as before |
| H2: "fallback (implausible offset)" with the x above the head | The seated NPC's frame isn't at the floor (15.10). Paste the dump |
| "pose busy" or "pose torn" on most reads | The game writes the pose during our frame update. Paste the counts |
| `VirtualQuery` above 0 often, or µs largest over 500 | Pages outside the working set. Paste the reads line |
| "stopped: view shaking around the head" with many held or fallback frames | The switching rules are not enough for real failures. Paste the dump and trace |
| The x keeps gliding between the head and the old height on a still NPC | Reads failing about half the time. Paste the fail counts |
| The x is a little low on every NPC | Raise Aim offset up. Report the value |

**Pass:** H0 with no fps change; H1 and H2 with the x on the head; H3 with no jumping; no crash anywhere; dumps returned.

## 16. Aimbot reactivity

Date: 2026-12-18. Prompt: `docs/handoff-prompts/agent-1-aimbot-reactivity.md` (after the user's head-bone test: "sometimes
slow to react", for example after a kill, then a press on another NPC walking around). SDK worktree
`C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone`, branch `aimreact` off `headbone` at `98b194cb`.

- Commits `98b194cb..421ec58e`: 3 commits, signed, local only, not pushed, not installed.
  - `182fab87`: time to on target readout (measurement).
  - `bdb0be0a`: lead warm-up (fix).
  - `421ec58e`: the readout also records why a first lock had no cache.
- Every commit built with `BUILD OK`, exit 0, no `warning C`.
- `dumpbin /imports`: `ZHMModSDK.dll` and `KERNEL32.dll` only (dumpbin lists kernel32 twice, in two cases).
- DLL: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone\_build\x64-Release\Mods\AimAssist\AimAssist.dll`.
- `git diff headbone --stat`: `Mods/AimAssist/Src/AimAssist.cpp` +171 −2, `AimAssist.h` +41. `BoneRead.*` untouched.
- Model: `tools/aimreact/react_model.py`, its output `react_model_output.txt` (this repo). Line numbers below are at
  `421ec58e`.
- Nothing ran in the game. C: had 17 GB free throughout.

**Verdict in short.** Two causes that only happen sometimes, both tied to the last shot; both are safety rules, so both
are left for the user to decide (16.4):

- **Likely the bigger one, found in the code: a calibration near a shot isn't kept.**
  - A press without a cached gain calibrates: about 0.33 s of settle, then the pulses, so 455 to 800 ms to within 1 deg
    (13.3 B) against 24 to 133 ms cached.
  - If a shot was within 1 s of any calibration frame, the gain it measured is thrown away (`:4105`, `:4132`). Since
    the calibration starts about 0.33 s after the press, any calibrating press within about 0.67 s of a shot (the kill
    shot included) ends that way.
  - The next press then calibrates again. The chain only breaks on a press that comes 0.7 s or more after the last
    shot, which in a fight may be rare.
  - It starts with any drop: the first press of a level, or a stop that drops the cache.
- **Smaller, confirmed in the model: the soft start after a shot.** The soft start's 1 deg-a-frame cap can't come off
  until 1 s after any shot. A press within a second of a shot is 1.3 to 3 times slower to reach 1 deg: 33 to 150 ms
  more at 60 fps, 12 to 43 ms at 165 fps.
- **Fixed:** the lead's warm-up. On a moving NPC, the lead was at 25 to 53% of the NPC's speed when it switched on.
- **The rest:** ruled out from the code. The readout tells all of these apart in game.

### 16.1 Measurement added (`182fab87`)

There is one entry **per lock**: a press's first lock, or an auto switch re-lock. The last 10 are kept across presses
in `m_ReactLog`, a game-thread member of `AimAssist`, because `StartAimbot` resets `AimbotRun`. A copy goes out under
the existing `m_AimbotMutex` in `PublishAimbotStatus` (`:4419`). The window shows the entries under the status,
newest first (`DrawReactLog` `:4880`). The dump writes one `[AimAssist] react N:` line each (`LogReactLog` `:4901`).

| Field | Set at |
|---|---|
| press or re-lock, target index in the press | `OpenReactEntry` (`:4839`), from `PickTarget` (`:3640`) |
| gain source ("cached" / "measured this press"), and for a first lock with no cache, why: the cache's note at that moment, for example "not kept: a shot's recoil may have moved the camera during the pulses" (`421ec58e`; a kept recalibration overwrites the note, so the dump's own cache line can't show it) | same |
| angle off the crosshair at the lock | same |
| ms since the last shot at the lock ("no shot seen" if none) | same, from `m_LastShotTime` |
| lock: ms from the start (the press, or the loss for a re-lock: the retarget delay is inside) | same |
| within `c_OnTargetDeg` (1 deg, both errors): ms, frames, and bone / bone held / fallback on that frame | `StepAimbot` (`:3518`) |
| on the head (first dead-zone entry, 3 cm): ms | `StepTracking` (`:4283`) |
| soft start over: ms | `StepSoftStart` (`:3981`) |
| frames whose turn the soft start's 1 deg cap cut | `StepTracking` (`:4358`) |
| how it ended (stop reason or switch reason), "running" while it runs | `CloseReactEntry` (`:4863`), from `LoseTarget` (`:3824`) and `StopAimbot` |

Example line: `re-lock, target 2, cached, 6.3 deg off, last shot 112 ms before: lock +150 ms, within 1 deg +283 ms
(23 frames, bone), on the head +333 ms, soft start over -, 1 deg cap cut 8 frames; ended: target died`.

How to read it:

- `cap cut` above about 3 with `last shot` under 1000 ms is the soft start after a shot (16.2, suspect 3).
- `measured this press (no cache: ...)` with `lock +330 ms` or more is a calibration (suspect 2). The note in brackets
  says why there was no cache. `not kept: a shot's recoil ...` there means the previous press's calibration came
  within 1 s of a shot.
- `target 2` or later, with the earlier entry ending in a switch, is a re-lock (suspects 4 and 5).
- `fallback` on the 1-deg frame is the bone fallback (suspect 1).

### 16.2 Diagnosis, suspect by suspect

Model setup: 10 m, start 10 deg off, 2 frames of lag (the measured lag), Strength 0.4, Lock speed 720, aim-in gain 1.3x
for 0.3 s. Full tables in 16.5.

**1. Head-bone ramp and fallback at a new lock: ruled out as the common cause.**

- `PickTarget` seeds the hold from the candidate's read (`m_HasBoneOffset = s_Choice.m_HasBone`, `:3630`) and clears
  the aimed offset (`m_HasAimOffset = false`, `:3635`).
- So the first `ResolveLockedHead` aims at the joint as soon as the read works (`:3711`): `m_InFallback` is false and
  there is no ramp, because a ramp needs a previous aimed offset.
- The fallback path needs a failed first read **and** no seed: the candidate was outside the 16 read that frame, or its
  read failed too. Then the aim starts on foot + 1.65 m, waits 4 good reads, and glides at 3 m/s.
- What that costs:
  - standing NPC: the points are 4 cm apart (0.23 deg at 10 m), so the 1 deg time doesn't change and the glide is
    38 to 80 ms;
  - seated NPC: 44 cm apart (2.5 deg at 10 m), 171 to 213 ms of glide.
- The probe log showed 0 busy and 0 torn reads. The readout's head source on the 1-deg frame shows it if it happens.

**2. Calibration cache: confirmed in the code. Likely the larger cause, size unknown until the readout comes back.**

- **Cost:** a press without a usable cache waits for the A6 settle (`StepAimbotSettleCheck`, at least 0.3 s, about
  0.33 s), then calibrates. That is 455 to 800 ms to within 1 deg (13.3 B), against 24 to 133 ms cached, with a small
  twitch.
- **What drops the cache:**
  - a new scene (`:3326`);
  - render FOV changed at the end of the aim-in (`:3936`), which also stops the press;
  - wrong way at the start (`:3989`);
  - not consumed and gain no longer fits (`:4188`, `:4194`);
  - growth stop (`:4231`);
  - oscillation (`:4245`);
  - **a calibration that saw a shot isn't kept** (`:4132`), or one during which the mouse moved (`:4129`).
- **The last one makes a chain after any drop:**
  - `StepAimbotCalibration` ORs `ShotWithin(now, c_RecoilProgressGrace)` (1 s) into `m_ShotDuringCalibration` on every
    calibration frame (`:4105`).
  - `m_LastShotTime` (`:2597`) belongs to `AimAssist`, not to the press, so the shot can come before the press.
  - The calibration starts about 0.33 s after the press and runs 11 to 13 frames (13.2). So a calibrating press that
    starts within about 0.67 s of the last shot, or one where the user fires in its first ~0.4 s, measures a gain,
    tracks with it, and then **doesn't keep it**.
  - The next press calibrates again. In a fight, where the user shoots, lets go and presses again quickly, this can
    repeat until a press comes at least about 0.7 s after the last shot.
  - The chain starts at the first press of a level (nothing cached yet), or after any drop above.
- **The user's case fits it:** a kill, then a press on the next NPC, about 0.5 to 0.8 s slower "sometimes" (when the
  cache happens to be empty), and the lock still lands on the head.
- A death itself doesn't drop the cache: `LoseTarget` (`:4020`) switches or stops. Within 0.3 s of a shot the growth
  and oscillation checks are off, and within 1 s the progress check is. A frame gap (pause, menu) stops the press but
  keeps the cache.
- **Not changed.** The rule keeps a recoil-spoiled gain out of the cache: a wrong cached gain is what the soft start and
  the stops have to catch later. The scratch model has no recoil camera motion, so it can't show a shorter window is
  safe. This is question 2 in 16.4.
- **How the readout shows it:** `measured this press (no cache: not kept: a shot's recoil ...)` with `last shot` under
  about 700 ms.

**3. Lock speed, soft start and stops: the soft start after a shot is confirmed in the model.**

- **Lock speed:** `s_SpeedTurn` (`:4353`) is 720 deg/s × min(frame, 1/30 s), which is 12 deg a frame at 60 fps and
  4.4 at 165. At 10 deg off, the loop (k = 0.4 of the remaining error) is the limit, not this cap. Ruled out.
- **Soft start (`StepSoftStart` `:3952`):**
  - On every cached lock (`:3566`) and every re-lock (`:3773`), the turn is capped at 1 deg a frame (`:4354`) until the
    camera has turned 0.5 to 2 times what was sent.
  - **Within 1 s of a shot, the check starts over every frame (`:3956`)**, so the cap can't come off until a second
    after the last shot.
  - `m_LastShotTime` (`:2597`) is an `AimAssist` member, so a shot before the press counts.
  - So a press right after a kill (the user's case) runs capped. A press long after the last shot runs capped for
    only about 2 frames.

| Press 10 deg off, lag 2 | no shot in the last 1 s | last shot 0.2 to 0.9 s before |
|---|---|---|
| 60 fps standing | 100 ms to 1 deg (cap cut 2 frames) | 133 ms (6 frames) |
| 60 fps walking 1.5 m/s | 100 ms (2) | 150 ms (7 to 8) |
| 60 fps running 4 m/s | 100 ms (2) | 167 to 200 ms (7 to 10) |
| 165 fps standing / walking / running | 36 ms (2) | 48 / 55 / 55 ms (6 to 7) |
| Without the cap (the "nocap" option, 16.4) | 67 / 67 / 100 ms at 60 fps; 24 ms at 165 fps | same |

- **It grows with the start angle:** walking at 60 fps with a shot 0.4 s before, 14 deg off takes 217 ms against
  67 ms without the cap (A2).
- **Re-locks:** the soft start is re-armed with the same recoil reset, and the 3-frame re-lock hold (`:3793`) resets it
  too. A re-lock after a kill with one NPC left: 300 ms from the loss at 60 fps against 250 without the cap; at
  165 fps, 206 against 188 (T).
- **This fits "sometimes": it depends on how soon after the last shot the press comes.**
- **It is not big.** At 165 fps it costs 12 to 43 ms. At 60 fps it costs 33 to 150 ms, rising with the angle. Whether
  that is what the user felt as "noticeably longer", the readout will show (`last shot` against `cap cut`).
- **Camera-jump check, total-turn cap, turned-away and oscillation checks:** they only stop, they never slow a turn.
  Ruled out.

**4. Candidate choice at the press: ruled out for "lands on the right head, late".**

- `PickTarget` → `ChooseTarget` (`:3601`) takes the smallest angle to the head inside the cone, alive only:
  `CollectActors` drops actors with `IsAlive()` false (`:1546`), so a corpse is never picked unless `IsAlive` stays
  true.
- A live target is never replaced by another (14.3). If the first pick were the wrong NPC, the aim would stay on it,
  not move on to the walking one, unless it was lost (left the cone and so on). Then the switch is a re-lock after the
  retarget delay.
- The readout shows that as two entries: target 1 ending in a switch reason, then target 2.
- NPCs behind walls can still be picked (no line of sight). Unchanged.

**5. Lead and retarget delay.**

- **Lead warm-up: confirmed, fixed** (16.3).
  - The filter started at 0 velocity, and the lead is used from 4 samples (`c_LeadMinSamples`). At that point it had
    reached 1 − (1 − dt/(0.08 + dt))^4: **25% of the speed at 165 fps, 53% at 60 fps**. It took about 0.24 s to reach
    95%.
  - A mover trailed the head for that time.
- **Retarget delay: confirmed as a fixed cost, kept.**
  - The default is 0.15 s (`m_RetargetDelaySeconds`, used at `:3672`). It is half of a re-lock (B: median 176 to
    300 ms from the loss).
  - It is the same every time, so it isn't "sometimes", and it doesn't apply to a fresh press, which is the user's
    case.
  - It was a deliberate spec choice ("so the kill is visible", tracking prompt 6.2). The slider already goes to 0.
  - Not changed.

**6. Head-bone read gating: ruled out.**

- Reads are capped at 16 a frame, for the candidates nearest the crosshair (`c_BoneReadsPerFrame`, `:1040`).
- The locked target is read every frame on top of those, by `ResolveLockedHead` from `UpdateLockedTarget`, starting on
  the lock frame. So a locked target's point is never stale.
- A candidate outside the 16 only misses the seed, which suspect 1 covers.

### 16.3 What changed

| Commit | Change | Old | New |
|---|---|---|---|
| `182fab87` | Time to on target readout (16.1) | press-level times only, first target only | per lock, last 10, in the window and the dump |
| `421ec58e` | Readout: a first lock with no usable cache records the cache's note (why) | — | `(no cache: ...)` after the gain source |
| `bdb0be0a` | Lead warm-up: `StepLeadEstimate` (`:926`, weight at `:933`). While fewer than 4 samples are in, the weight is max(filter weight, 1 / (n + 1)), so the first 4 steps are averaged; from the 4th sample on the filter is unchanged. `c_LeadAverageFirstSamples` = false gives the old filter | lead at 25% (165 fps) / 53% (60 fps) of the speed when it switches on | at the measured speed (average of 4 steps) |

What the warm-up does, in the model (C: 10 seeds × start 1 and 10 deg per cell, no shot):

| 2 frames of lag | Before: on the head, mean miss | After |
|---|---|---|
| 60 fps, 10 m, 1.5 m/s | 233 to 250 ms, 1.8 to 2.4 cm | 217 to 225 ms, 0.2 to 1.2 cm |
| 60 fps, 10 m, 4 m/s | 283 to 317 ms | 233 ms |
| 60 fps, 5 m, 1.5 m/s | 267 to 292 ms | 225 to 233 ms |
| 165 fps, 10 m, 1.5 m/s | 76 ms, 2.1 to 3.9 cm, 2 to 2.8 dead-zone changes | 73 to 76 ms, 0.2 to 2.9 cm, 1 to 1.6 changes |
| 165 fps, 10 m, 4 m/s | 112 to 118 ms, 2.8 to 4.5 cm | 79 to 85 ms, 0.3 to 2.6 cm |

- No stop in any cell, with foot noise of 0, ±1 and ±3 cm a frame.
- **At 3 frames of lag and 60 fps it is mixed:** on the head 8 to 33 ms later in C, and 100 ms later in one A2 cell
  (7 deg). The worst turned-away run rises from 2 to 4 (the stop is at 6), and dead-zone changes from 1.0–1.4 to
  1.5–2.4.
- At 165 fps and lag 3 it is better or equal on runners, and up to 9 ms later on walkers.
- The measured lag is 2, 3 at worst. See 16.10.

**Root snaps (model F).** The case uniform noise can't show is a single odd step right after the lock or a restart: the
first sample now carries its full weight, where the old filter gave it 7 to 17%. Tested with a walker at 10 m and a
0.10 or 0.15 m root step on the frame after the lock, or right after a restart. The step either persists ("snap") or
lasts one frame ("glitch"). Mean miss from the step to 0.5 s, all 8 cases per row:

| | Before: mean / worst case, worst turned-away run | After |
|---|---|---|
| 60 fps, lag 2 | 6.1 / 8.4 cm, 0 | 6.1 / 10.0 cm, 0 |
| 60 fps, lag 3 | 7.6 / 12.0 cm, 2 | 8.0 / 14.1 cm, 4 |
| 165 fps, lag 2 | 3.6 / 4.6 cm, 0 | 1.7 / 2.8 cm, 0 |
| 165 fps, lag 3 | 3.6 / 5.6 cm, 0 | 2.3 / 3.9 cm, 1 |

- At 60 fps a persistent snap is worse by 1 to 2 cm, and a glitch is better. No stop in any case; the worst
  turned-away run is 4 (the stop is at 6).
- **A variant was also tried and not shipped:** the first sample's weight capped at 0.5. At 60 fps and lag 3 its worst
  case is 12.5 cm (run 3), but it is worse in every other row (165 fps lag 2: 2.7 cm against 1.7) and slower onto a
  mover at 60 fps (238 against 225 ms).

### 16.4 Not changed, for the user to decide

Both causes found are safety rules tied to the last shot. Both are left exactly as they were, because changing either
one relaxes a safety mechanism (the prompt's stop-and-ask rule).

**Question 1: the soft start after a shot.** Making the press after a kill faster means letting a gain the camera has already confirmed start without the 1 deg cap,
or with a higher one. The condition I modelled: the soft start passed, or the calibration measured the gain, with no
frame gap, scene change or drop since. The soft start's wrong-way stop would still run.

Modelled options:

- `cap2`, `cap3`: the cap for such a gain is 2 or 3 deg a frame.
- `nocap`: no cap.
- In all three, a turn over 2x what was sent puts the 1 deg cap back for that lock.

| Option | Mean ms to 1 deg, user's case (48 cells: shot 0.4 s before, 60/165 fps, lag 2/3, standing/walking/running, 3 to 14 deg) | Cells slower than now | Worst swing past the start error if the cached gain is really 4x too small (a scope or another FOV) | 3x too small | Wrong sign |
|---|---|---|---|---|---|
| now (cap 1) | 101 | — | 0 deg | 0 deg | 21.0 deg |
| cap2 | 64 | 0 | 6.4 deg | 1.0 deg | 22.0 deg |
| cap3 | 66 | 7 | 15.3 deg | 6.5 deg | 20.8 deg |
| nocap | 69 | 7 | 32.6 deg | 12.5 deg | 24.5 deg |

- Every option ends the wrong-gain cases on a stop: "camera jumped", "view shaking" or "left the cone". They differ in
  how far the view swings before the stop.
- With the cap, a 3 to 4x gain error never swings past the start. **That is what the soft start is for (13.3 F), so
  raising the cap relaxes it.** The prompt says to stop and ask before that.
- Why I can't make it safe with a FOV check: a gain that wrong would most likely come from a different FOV (a scope).
  The FOV can only be compared with the cache's at the end of the aim-in, 0.3 to 0.5 s after the press. At the press
  it is still the hip FOV.
- `cap2` is the only option that is never slower than now and swings least. It is not built. If the user wants it, it
  is a small change: a "confirmed" flag on `GainCache`, cleared by `DropCachedGain`, a scene change and a frame gap,
  plus a named constant for the cap.
**Question 2: a calibration near a shot isn't kept (16.2, suspect 2).**

- Options, none built:
  - (a) keep it as it is;
  - (b) only count shots fired during the pulses, not shots before the press;
  - (c) keep the gain anyway when the calibration's own checks passed.
- Each lets a gain measured during a recoil recovery into the cache. 13.3 G modelled recoil recovery as lasting up to
  1 s, which is why the window is 1 s.
- The readout first: if the slow presses show `no cache: not kept: a shot's recoil`, this is the cause and worth
  deciding. If they don't, it isn't.

- Not touched either: **the 1 s recoil reset itself.** 13.3 G records that it was added because a recoil recovery
  tripped "wrong way at the start", and that stop drops the cache, which makes the next press a calibration. The
  scratch model has no recoil camera motion, so it can't show that shortening the reset is safe.

### 16.5 Model numbers (`tools/aimreact/react_model.py`)

- **What it is:** the per-frame tracking as built:
  - the lag (a value published at frame k is taken at k + 1 and shows in the pose at k + L);
  - the predictor and lead law, the lock speed cap;
  - the soft start with its recoil reset, the 3-frame re-lock hold;
  - the dead zone;
  - the lead filter;
  - the turned-away, oscillation, camera-jump, cone and total-turn stops;
  - the cached press's aim-in (gain 1.3x for 0.3 s).
- **Simplifications:** camera at the origin, no orbit; head joint read every frame.
- Output: `tools/aimreact/react_model_output.txt`.

**T. The prompt's table**, ms to within 1 deg / to on the head, lag 2.

- Press: cached gain, start 10 deg off.
- Re-lock: auto switch, the dead NPC shot 0.1 s before the loss, retarget delay 0.15 s, N NPCs at 8 to 25 m within
  ±15 deg (40% standing, 40% walking, 20% running), 300 fights per row, median from the loss.

| fps | Case | Last shot | before (`98b194cb`) | **after (`421ec58e`)** | cap2 (not built) | nocap (not built) |
|---|---|---|---|---|---|---|
| 60 | standing 10 m | none | 100/150 | **100/150** | 83/133 | 67/117 |
| 60 | standing 10 m | 0.4 s | 133/200 | **133/200** | 83/150 | 67/117 |
| 60 | walking 1.5 m/s | none | 100/183 | **100/150** | 100/183 | 67/200 |
| 60 | walking 1.5 m/s | 0.4 s | 150/233 | **150/217** | 100/183 | 67/200 |
| 60 | running 4 m/s | none | 100/400 | **100/400** | 100/400 | 100/400 |
| 60 | running 4 m/s | 0.4 s | 200/400 | **200/400** | 100/400 | 100/400 |
| 60 | re-lock after a kill, 1 / 3 / 10 NPCs | 0.1 s | 300/417, 217/350, 183/300 | **300/417, 217/333, 183/300** | 250/367, 217/333, 183/300 | 250/367, 217/333, 183/300 |
| 165 | standing 10 m | none | 36/55 | **36/55** | 30/48 | 24/42 |
| 165 | standing 10 m | 0.4 s | 48/73 | **48/73** | 30/55 | 24/42 |
| 165 | walking 1.5 m/s | none | 36/55 | **36/55** | 30/55 | 24/42 |
| 165 | walking 1.5 m/s | 0.4 s | 55/79 | **55/79** | 30/55 | 24/42 |
| 165 | running 4 m/s | none | 36/61 | **36/55** | 36/61 | 24/67 |
| 165 | running 4 m/s | 0.4 s | 55/85 | **55/79** | 36/61 | 24/67 |
| 165 | re-lock after a kill, 1 / 3 / 10 NPCs | 0.1 s | 206/248, 176/218, 152/206 | **206/248, 176/218, 152/206** | 188/236, 176/218, 152/206 | 188/230, 176/218, 152/206 |

- The running row at 60 fps reaches the head at 400 ms in every build. It is held back by the dead zone's "error
  stopped moving" rule, not by the turn.
- In the re-lock rows, 150 ms of each number is the retarget delay.
- With 3 or 10 NPCs the nearest is closer than about 5 deg, so the soft start makes no difference.
- Model only. The re-lock geometry, the NPC mix and the kill timing are assumptions.

### 16.6 Every code path where the game gets a value other than the user's

- **Unchanged:** the detour (`ZInputAction_Analog`, `:2217`), `FindLookDelta`, `PublishLookOutput` and
  `ClearLookOutput` (`:3182`). The replace and add paths, the clear race and the waiting state are as in 13.6 and 14.6.
- **What changed is one published value.** In tracking, during the first frames after a lock or a lead restart, the
  lead turn w is computed from a warmer estimate. From the 4th sample on, the estimate starts near the measured speed
  instead of at 25 to 53% of it. So w in those frames is up to 2 to 4 times larger than before. It is still clamped
  to 10 m/s, divided by ρ at most ×2, set to 0 if not finite, scaled by the Lead slider (0 = no lead, as before), and
  capped with the whole turn by the lock speed and the soft start.
- The readout publishes nothing, and no other publish site changed.

### 16.7 Cost per frame

- **Readout, game thread:**
  - up to 4 checks of `m_ReactOpen` a frame, plus a few float writes on the frames a milestone is reached;
  - one `steady_clock` difference per milestone;
  - in `PublishAimbotStatus`, a copy of `ReactLog` under the existing lock: 10 entries of about 64 bytes.
  - No allocation. `std::format` runs only on the render thread (window) and in the dump.
- **Lead:** one `std::max` and one division per tracking frame while fewer than 4 samples are in.
- Not measured in game. The existing cost readout (`UpdateAimbot` µs) includes all of it.

### 16.8 Self-check

| Check | Result |
|---|---|
| Null check on every pointer | No new game pointer. `CurrentReactEntry` returns null unless the press has an open entry, and every caller checks it. The ring index is `m_Count % 10` with `m_Count ≥ 0` |
| Loops bounded | New loops: the window and dump lists, `i < min(m_Count, 10)` |
| No pointers kept across frames | The ring holds values and string literals: the gain source, end reasons and `ReactSourceName`. `CurrentReactEntry`'s pointer is used and dropped within one call |
| No allocation in per-frame code | `ReactLog` is a fixed `std::array` member. `std::format` only in `DescribeReactEntry` (render thread, dump) |
| No writes to game memory | None. No new hook, no new `AddBindings`, no new action, no new game call |
| Finite numbers | Lead weight: `p_Seconds > 0` is checked first, and `1 / (n + 1)` with n ≥ 0. The velocity still goes through the non-finite reset and the 10 m/s clamp |
| `BoneRead.*` | Not edited |
| Files touched | `Mods/AimAssist/Src/AimAssist.cpp`, `AimAssist.h` (SDK). `tools/aimreact/`, this section (notes) |

**Every safety stop, still in place and unchanged** (lines at `421ec58e`):

| Stop | Where |
|---|---|
| Right mouse released, Aimbot unticked, scene clear, frame gap, SDK panel focus | `FindStopReason` `:1302`; release `:1324`; run from `UpdateAimbot` `:3342` |
| Panic key End | `HandlePanicKey` `:2554` |
| Stale output expiry, 50 ms | `c_MaxOutputAge` `:72`, checked in `FindLookDelta` `:2302` |
| Camera far from 47 | `CheckCamera` `:3860` |
| Camera jumped (1 m; forward over max(5 deg, 3x the expected turn)) | `:3890`, `:3901` |
| Total turn 2x FOV + 20 deg | `StepAimbot` `:3528` |
| Render FOV differs from the cache's | `StepAimIn` `:3936` |
| Wrong way at the start | `StepSoftStart` `:3988` |
| Look input not consumed (calibration, tracking) | `:4110`, `:4187` |
| Gain no longer fits | `:4193` |
| Growth stop (turned away 6 frames) | `:4230` |
| Oscillation (4 sign changes in 16 frames) | `:4244` |
| Soft start cap, 1 deg a frame | `:4354`, unchanged |
| The user gets the mouse back at once | `StopAimbot` (`:4386`) calls `ClearLookOutput` first, before `CloseReactEntry`. `LoseTarget` too (`:3824`) |

### 16.9 Deviations

- **Neither the soft start nor the "not kept after a shot" rule is changed,** although they are the two causes found.
  Changing either relaxes a safety mechanism: the stop-and-ask rule (16.4).
- **The retarget delay default stays at 0.15 s.** It is not "sometimes" and not the user's case, and it was a spec
  choice.
- **Measured per lock, not per press,** so re-locks show too. The readout adds "on the head" (dead zone), the soft
  start end, frames cut by the cap, and ms since the last shot. Reason: 1 deg at 10 m is about 17 cm, wider than a
  head, and the shot time is what tells suspect 3 apart.
- **The warm-up only affects the first 4 samples,** so the steady filter is exactly the old one.

### 16.10 Untested

- **Nothing ran in the game.** Every number is the scratch model's.
- How often the user's presses come within 1 s of a shot. The readout shows it.
- Whether the cache is dropped in a fight (suspect 2). The readout and the cache note show it.
- The real lag in a fight, and whether the warm-up's lag-3 cost at 60 fps shows up. A noisy NPC root at a run was
  modelled only as uniform ±1 to 3 cm a frame.
- `IsAlive` timing at a kill, as in 14.11.
- What recoil does to the camera, so whether the 1 s recoil reset or the 1 s calibration window could be shorter.
- Root snaps were modelled as a single 0.10 to 0.15 m step (16.3). Real animation snaps, dodges and ragdolls were
  not.

### 16.11 Least sure

**Which of the two causes the user felt.**

- The not-kept calibration (0.5 to 0.8 s more) fits "noticeably slower, sometimes" best. It needs the cache to be
  empty, and only the readout shows how often that is.
- The soft start after a shot is certain to happen, but it is small: 33 to 150 ms at 60 fps, 12 to 43 ms at 165 fps.
- If the slow entries show neither `no cache: not kept` nor a high `cap cut` with a recent `last shot`, the cause is
  somewhere the code and the model don't show.
- The test script is built to tell these apart before anything else changes.

### 16.12 In-game test script: reactivity

- Offline, single-player, a Hitman 1 mission with several NPCs, some walking. Mouse.
- **Install is not part of this.** The user copies the DLL as in section 9, from
  `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone\_build\x64-Release\Mods\AimAssist\AimAssist.dll`.
- Defaults as in 15.11: Strength 0.4, Lock speed 720, FOV 15, Hard lock, Auto switch on, Retarget delay 0.15, Lead 1,
  Use head bone on.
- Note your frame rate (top of the ESP window or any fps counter).
- The readout is the "Time to on target" list under the status in the AIMBOT window. The dump writes it as
  `[AimAssist] react 1:` (newest) to `react 10:`.

- **R0.** Make one press on anyone first, so the gain is cached. The first press of a level calibrates (small twitch).
- **R1. Standing NPC, no shooting.** Wait 2 s without firing. Put a standing NPC at about 10 m, 5 to 10 deg off the
  crosshair, and press. Hold 1 s, let go. Do it 3 times.
- **R2. Walking NPC, no shooting.** The same with an NPC walking across. 3 times.
- **R3. Running NPC,** if you can make one (alert a guard). 2 times.
- **R4. The user's case.** Kill an NPC, let go, and **right away** press on another NPC walking around. Note whether it
  felt slow. Do it 3 times. Then once more, but wait 2 s after the kill before pressing.
- **R5. Auto switch.** Hold right mouse through a kill with another NPC in the cone. 2 times.
- **R6. Dump:** after the last step, Insert, then **Dump aimbot result to log**. It holds the last 10 locks. If a press
  felt slow, dump right after it, before pressing again.

What to paste back:

- every `[AimAssist] react N:` line;
- the `status`, `settings` and `gain used ... cache now ...` lines;
- your frame rate;
- which of the R4 presses felt slow.

| You see on a slow entry | Meaning |
|---|---|
| `last shot` under 1000 ms, `cap cut` 4 or more, `soft start over -` | The soft start after a shot (16.2, 3). Question 1 in 16.4 |
| `measured this press (no cache: not kept: a shot's recoil ...)`, `lock +330 ms` or more | The last calibration came within 1 s of a shot, so it wasn't kept, and this press calibrated again (16.2, 2; question 2 in 16.4) |
| `measured this press (no cache: <another note>)` | The cache was dropped for that reason: the press calibrated |
| `target 2` or more with a switch before it | A re-lock: the first pick was lost (16.2, 4). The 150 ms delay is in `lock +` |
| `within 1 deg ... (fallback)` | The bone read failed at the lock (16.2, 1) |
| `lock +` high on a press with `target 1` | No target in the cone at the press: the press waited (auto switch) |
| Every entry fast, but it still felt slow | It is something the readout doesn't see: say what it looked like |

**Pass:**

- R1 and R2 entries "within 1 deg" under about 150 ms at 60 fps and 60 ms at 165 fps;
- no stop in any entry's end other than "right mouse released" or a switch reason;
- the dump returned.
