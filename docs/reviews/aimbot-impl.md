# Aimbot v1 (head, hold right mouse): implementation report (Agent 1)

Date: 2026-12-16. Spec: `docs/specs/aimbot.md` (approved, with the user's answers). Prompt:
`docs/handoff-prompts/agent-1-aimbot.md`. SDK clone branch: `aimbot`, made from `aimtest` at `1d783e49` (local only,
never pushed, no upstream set). Game targeted: 3.300.1.0. Nothing was run in the game.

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

- A cached gain 3× too small or too large triggers "gain no longer fits" after 0.18 s (ratios 3.0 / 0.33). The cache
  is dropped and the next press measures again.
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
| Null checks | Detour: `th`, `th->m_szName`. Game thread: `GetCurrentCamera`, `GetLocalPlayer` and its spatial entity, `Globals::ActorManager`, each actor entry's interface pointer before `QueryInterface`/`IsAlive`, the outfit pointer (type check only, plus the plausibility test). `Digital` only after `AddBindings` returned true. |
| Non-finite values | The camera and every actor position are checked finite. Every range, angle, distance and ratio test is written so NaN fails or stops (`!(x <= limit)`). Calibrated g must be finite and non-zero, and cached gains are always finite. Slider values: only finite values inside the range are stored (`DrawClampedSlider`, `AlwaysClamp`). A non-finite delta is never added. |
| Loop bounds | Actor loops: `size() ≤ capacity()` checked, then `< size()` (500 max). `ChooseTarget` also bounds by the frame's array. Name copy: 48 bytes read at most. Slots 64, u_ref ring 128, traces 512 rows each. Calibration at most 3 + 6 + 3 frames per axis. |
| No pointers across frames | None kept. The locked target and the camera entity are stored as `uintptr_t` and only compared with live values. The pointer used is always the live array's or `GetCurrentCamera`'s, in the same frame. `m_ActorFrame` holds values only. |
| No per-frame heap allocation (game thread, detour) | Fixed arrays (`ActorFrame` about 12 KB, two traces about 16 KB each). Strings are formatted only on the render thread and in the dumps. |
| Locking | Detour: atomics only. `m_AimbotMutex`: one short scope per game frame (status, cache copy, one trace row) plus one for the type check. Render thread: one for the window, one for the marker, one for the type line. No game call and no ImGui call while holding it. |
| Game-memory writes | Same as the nudge test: the return value of `Analog` for the two chosen names, and `AddBindings` at engine start. The binding string now also carries `AimAssistPanicKey=tap(kb,end)` (one call, as before). `Digital` writes only our own three `ZInputAction` members' `m_pkMap`/`m_iSeq` (aim key, panic key, `eIAKBMAim`). |
| OS input | None. Grep for `SendInput`, `mouse_event`, `keybd_event`, `SetWindowsHook`, `RegisterRawInput`, `GetAsyncKeyState`, `GetKeyState`, `SetCursorPos` finds nothing, and there is no `user32` import. Keys are read only through the game's own input system. |
| Online | Nothing touches the network or online features. `Mods/Hitmen` not touched or built. |
| Off by default | `m_AimbotEnabled`, `m_NudgeEnabled`, `m_FindLookInputs`, `m_CheckActorType`, `m_EspEnabled` all start false and nothing is saved. With all off, the detour's first branch returns `Continue` after two atomic loads (stamp is 0). The panic key isn't read unless the aimbot is ticked, and `eIAKBMAim` isn't read unless the AIMBOT window is open. |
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
| The detour reads a published delta within 1.5 measured frames (F5) | L = 2 fits two orderings. If `Analog` runs after our update in the same frame, the read age is about 0. If it runs early in the next frame, the age is about 1 frame, which leaves only half a frame of margin, and the smoothed frame time won't widen it for one slow frame. Then a frame over 1.5× the average drops that frame's delta. This applies to the nudge test too, which worked in-game with the old 50 ms window. | "Calls per frame" in either dump clearly under 1.0. Hits are counted only after the age check, so this shows expired deltas directly. Turning gets slower; the gain and the progress check stay right because both use the input actually consumed. |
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
- The F5 lifetime (section 8). It changes the proven nudge path too. Steps 2b and 4 check "calls per frame".

**Least sure about:** the 30-frame progress check while tracking (D4).

- It's new logic and the only evidence for it is the model.
- It assumes the camera turns only from look input, with the measured one-frame step from "consumed" to "seen".
- In-game camera smoothing, camera collision near walls, or a game aim-assist could push the ratio outside 0.4 to
  2.5 with a correct gain.
- That would give false "gain no longer fits" stops. Each one also drops the cache, so the next press calibrates
  again (a jerk).
- If that shows up in the test, the dump shows the ratio. The fix would be to widen the band or make gain-off only
  drop the cache without stopping.
- Close second: the F5 lifetime (section 8). At worst it slows turning rather than breaking it, and "calls per
  frame" shows it at once.

## 11. In-game test script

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
     aimbot. Untick **Nudge test**.
3. Tick **Aimbot** (the Nudge test gets unticked if it was on) and close the panel. Point at a wall with no NPC
   inside the cone. Hold right mouse: nothing turns, and the status says "stopped, no target: ...". Let go.
4. Stand 10 to 20 m from a standing NPC and put them near the crosshair (inside about 15 deg). Hold right mouse,
   hand off the mouse.
   - First press of the scene: after 47 aims in, the view twitches by a few degrees (the gain measurement), then
     turns to the head. The cyan "x" sits on the head, and the status reads "tracking, on the head".
   - Fire once: the shot goes where the "x" is.
   - Let go: the "x" disappears.
   - Press Insert, then **Dump aimbot result to log**. "Cached gain" should now say "measured this scene", and
     "calls per frame" should be about 1.0.
5. Press again on another NPC: no twitch this time ("Gain used ... (cached)").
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
10. Move the **Head height** slider, close the panel and press again: the "x" moves up or down with it.
11. Seated and crouching NPCs: note where the "x" sits (above or beside the head is expected). Point at a corpse or a
    knocked-out NPC: note whether either is picked. Corpses shouldn't be. Knocked-out NPCs probably are.
12. Optional: tick **Check actor type read (unconfirmed, read-only)**. Put a guard, a civilian and the mission target
    near the crosshair in turn, and note what the "Would pick" line says for each. Untick it.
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
| "Calls per frame" clearly under 1.0 in a dump | Deltas expire before the game reads them: the F5 lifetime is too tight (section 8). Report the dump. |
| "Game's own aim" stays "no" while 47 aims | The F7 cross-check doesn't read on this install. Harmless (display only). Report. |
| End does nothing with Aimbot ticked | `tap(kb,end)` didn't bind. Report. Untick by hand instead. |
| "no target" with an NPC plainly near the crosshair | Check the FOV and range sliders. The NPC may be under 1.5 m from 47 or between the camera and 47. The dump shows the candidate count. |
| Twitch on every press | The cache keeps being dropped. The dump's "cache now" note says why. |
| "stopped: gain no longer fits" or "look input not consumed" while hands off | See section 10, least sure. Report the dump (ratio and trace). |
| "camera turned away from the target 6 frames in a row" | Wrong gain sign or size. Report the dump. |
| "camera jumped" or "camera far from 47" in normal play | The backstop thresholds are too tight for this camera. Report the dump. |
| Wobble around the head | Strength too high for the frame rate. Try 0.2 and report. |
| Stays a little behind a walking NPC | Expected at low fps (about 11 cm at 60 fps, no prediction). Strength 0.45 roughly halves it. |
| Keeps turning in a menu or after a pause | The delta didn't expire. Bug, report. |

**Pass:**

- Step 0 is normal.
- Steps 2a and 2b behave as before.
- Steps 3 to 7 behave as described.
- Steps 8 and 9 show no stray turning.
- Step 13 shows no crash.
