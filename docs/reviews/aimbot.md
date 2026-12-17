# Aimbot v1: review (Agent 2)

Date: 2026-12-16. Reviewed `git diff 1d783e49..3585b1ee` (`aimtest..aimbot`, 12 commits) in the SDK clone against
`docs/specs/aimbot.md` and Agent 1's report `docs/reviews/aimbot-impl.md`. I skimmed `cfaf2fb9..1d783e49` only where
this diff changed it. Line numbers are in `Mods/AimAssist/Src/AimAssist.cpp` at `3585b1ee` unless another file is
named.

Nothing was built, installed or run. The SDK clone was only read. I also read the installed `HITMAN3.exe` once, to
check a key name. I ran one scratch Python model of `StepTracking`'s loop and stops. It lives in the session
scratchpad and isn't committed.

The range matches the branch: `aimbot` is at `3585b1ee`, the working tree is clean, and the diff touches only
`AimAssist.h` and `AimAssist.cpp` (+2033, -256). The built DLL's timestamp (17:35:40) is one second before the last
commit, so it is this code.

## 1. Verdict

**FIX THEN OK.** I found nothing that crashes, leaves the delta on, writes game memory beyond the binding, or touches
OS input or anything online. All the stops that should zero the output do zero it.

Two High findings need fixing before normal use:

- **A1.** If the gain the loop uses is too small for the camera's real gain, the loop settles into a steady shake,
  and none of the stops ends it while right mouse is held. A cached gain from another camera mode is one way to get
  there.
- **A2.** Firing a shot will probably trip the new tracking stops and throw away the cached gain.

Three Mediums and two Lows can ride along.

**Is it safe to install this build and run the first test steps (toggle-off behaviour, then the first lock on a
standing NPC) before the fixes? Yes**, with four conditions:

1. Keep the FOV slider at 5 deg or more (A4).
2. Within one scene, don't do any of these between presses (A1):
   - switch to a scoped weapon;
   - use the precision-aim key (it's `hold(cb,precisionaim)` in the exe, so it's whatever Options > Controls says);
   - change mouse sensitivity or invert Y in the options.

   Loading a new scene clears the cached gain.
3. If the view shakes, let go of right mouse. That ends it at once. End also works.
4. Firing in step 4 is fine. At worst the press stops and the next press measures the gain again (A2). The dump
   after the shot is useful evidence.

Why that is safe:

- **With everything off**, nothing new is live except the extra `tap(kb,end)` in the same `AddBindings` call. The
  detour still returns `Continue` after two atomic loads (`1680-1685`), because the stamp is 0. `end` is a real key
  name: it sits in the exe's key-name table next to `pgdn`, `del` and `home`.
- **On the first press of a scene** the gain is measured fresh. The calibration pulses stop at 2 deg (`564`). The
  loop output is clamped to 0.5 deg a frame at that gain. Every exit path clears the output (section "What I
  checked", item 2).

## 2. Findings

### A1. High: a too-small gain makes a steady shake that no stop ends

- **Where:**
  - `615-619` (`ComputeLookOutput`)
  - `2900-2912` (the cached gain is used without any check)
  - `105-107` and `640-671` (the progress band and its skip)
  - `3131-3152` (turned away)
  - `2964-2971` (camera jump)
- **Verified in source and in the model. What triggers it in the game is a guess.**

**What goes wrong.** The 0.5 deg-a-frame cap (review F1) is in units of the gain the loop uses, not the camera's real
gain. If the real gain is r times the gain used, one frame of output turns the camera up to 0.5·r deg, and the loop
gain becomes k·r. With the measured latency (L = 2), a P loop whose output hits the clamp goes into a limit cycle once
k·ρ·r is above about 1.

ρ = 1 − b/d is the orbit factor: b is the camera's distance behind its pivot near 47 (4.1 m in the probe dump, likely
less when aiming), and d is the camera-to-head distance. So the risk is mainly at range:

- **10 m NPC:** ρ is about 0.71, and both cases below are damped.
- **30 to 50 m:** ρ is about 0.88 to 0.92. The shake starts at r ≥ about 3.6 at the default strength 0.3, and at
  r ≥ about 1.8 at strength 0.6.
- **A closer aim-in camera** (smaller b) raises ρ, which moves the risk to shorter range.

**The model.** My scratch port of `StepTracking` has the dead zone, turned-away check, 30-frame window and
camera-jump check. ρ is applied to the error only; the camera turn, which feeds the progress ratio, still sees the
full r. Results with b = 4.1 m and the NPC 30 or 50 m from 47:

| Real gain / gain used | Strength | Error at the lock | Steady state | Stop that fired |
|---|---|---|---|---|
| 4× | 0.3 | 1 deg | cycle of about 6 frames, error up to ±1.8 deg, 2 deg of real turn a frame | none in 600 frames |
| 4× | 0.3 | 5 deg | same | "gain no longer fits" at frame 30 (ratio 4) |
| 2× | 0.6 | 1 or 5 deg | error up to ±0.9 deg, 1 deg a frame | none: ratio 2 is inside the 0.4 to 2.5 band |
| 3× | 0.3 | 1 deg | damped, converges | none needed |

At 10 m (ρ 0.71) the 4×/0.3 and 2×/0.6 rows are damped. The 4×/0.3 row with a 5 deg start still stops at frame 30.
A 6-frame cycle is about 27 Hz at 165 fps and 10 Hz at 60 fps.

In the idealised model the output hits exactly 0 for one frame in each half-cycle (−7.8, −7.8, 0, +7.8, +7.8, 0).
The oscillation stop below has to allow for that.

**Why each stop misses it:**

- **Turned away.** The camera turns against the last error on 2 frames per cycle, never 6 in a row.
- **Progress window.** Over 30 frames the cycle's expected turn sums to about 0. The window is then under 0.5 deg
  and is skipped (`651`). When a verdict is reached, a ratio up to 2.5 counts as "Fine".
- **Camera jump.** The limit is at least 5 deg a frame.
- **Total turn and the 2× FOV cone.** The shake stays within a couple of degrees of the head.

So the view shakes until right mouse is let go.

**Ways in:**

- **The cache outlives a change of camera mode.** It is only dropped on a new scene and on the tracking stops. So a
  gain measured with a scoped rifle, or in precision aim (`eIAKBMPrecisionAim`, `Enums.h:8842`), is used later with
  the pistol, or the other way round.
- **Zooming a scope out while holding.**
- **Changing mouse sensitivity in the pause menu.** A pause ends the press but keeps the cache.
- **Strength 0.6 with a gain about 2× off.**

**Evidence that the gain does change with camera state** (finding A6): in the real nudge trace the per-unit turn fell
by about 17% within 0.1 s, inside a single aim-in.

**Fix:**

- Add an oscillation stop. It fires when either axis changes sign 4 or more times in 12 frames while the error is
  outside the restart bound, and it stops the press and drops the cache. To count a sign change:
  - compare with the last non-zero output, or count error sign changes instead;
  - skip dead-zone frames without resetting the count.

  Agent 1 should show that it fires on the 4×/0.3 and 2×/0.6 rows at 50 m, and stays quiet on the walking-target
  sweeps from report section 3.
- On a press that uses the cached gain, close the first progress window after 10 frames.
- Cap the upper ratio at min(2.5, 0.9 / k).
- Optionally, drop the cache on a frame gap (pause or options), or key it to the camera FOV.

### A2. High: firing likely trips the turned-away and progress stops, and drops the cache

- **Where:** `3131-3152`, `3110-3126` and `2964-2971`.
- **Guess.** It depends on whether recoil moves the camera forward we read.

**What the game has.** A per-shot 2D recoil controller: `ZHM5WeaponRecoilController::m_vRecoil` and
`m_vAccumlatedRecoil` (`ZHitman5.h:423-428`). The SDK's Player mod offers "No recoil" by zeroing it
(`Player.cpp:678-693`).

**What happens if a shot kicks the camera up:**

1. The user fires while "on the head". The error grows past the restart bound, so output resumes.
2. For the length of the kick, the camera keeps moving up while the error points down.
3. Each such frame counts as "turned away". Six in a row is 36 ms at 165 fps.
4. Or, over the window, our output cancels the kick. The net camera turn is then near 0 while the expected turn is
   not, which gives "not consumed" or "gain no longer fits".

Every one of these stops also drops the cached gain (`3115`, `3121`, `3149`). So the next press twitches through a
calibration again.

Nothing in the design accounts for camera motion that comes from the game. Firing is the most common thing a user
does while the aimbot holds a head.

**Fix:**

- Read the game's own `eIAKBMShoot` (`Enums.h:8823`) read-only through `Digital`, as the F7 line reads `eIAKBMAim`.
- For about 0.3 s after a shot, don't count turned-away frames and don't close progress windows.
- Mark shots in the trace.

### A3. Medium: with a hand on the mouse, the turned-away and progress checks almost never run

- **Where:**
  - `1715` (user input is recorded only when a fresh delta is found)
  - `667` and `651` (any user input skips the window)
  - `3134-3136` (and skips the turned-away count)
- **Verified in source. How often a resting hand gives non-zero raw values is a guess.**

`m_UserInput` is the largest raw |value| on the two look names. Any non-zero value, even one count, marks the
30-frame window as "user moved", which skips it. It also zeroes the turned-away counter for that frame and the next.

Holding right mouse with a hand on the mouse usually produces a count or two of movement on many frames. So in real
use both checks are mostly off. They only run in the hands-off test. Then:

- A wrong or stale gain is stopped only by the 2× FOV cone and the FOV + 20 total-turn cap.
- A1 isn't stopped at all.

Second effect: on frames where the delta has expired (A5), the user's input isn't recorded at all. Those frames then
look hands-off when they aren't.

**Fix:**

- In the detour, sum the user's signed raw value per axis whenever the aimbot or nudge owns the output, not only when
  a delta is fresh.
- Add gain × that sum to the expected turn, and subtract it from the camera turn before the turned-away test.
- Skip only when the user's part is larger than ours.

### A4. Medium: FOV under about 3 deg means the first press of every scene fails during calibration

- **Where:**
  - `3029-3032` (the 2× FOV cone test runs every frame, calibration included: `2847`, `2859`)
  - `524` and `567-570` (the pulses always go the same way)
- **Verified in source.**

**Why it fails.** The yaw and pitch pulses each turn the camera 2.9 to 4.8 deg one fixed way (Agent 1's numbers;
about 3.9 at L = 2). After both pulses the head is up to FOV + about 5.5 deg off the crosshair, and the cone stop is
at 2 × FOV:

- **FOV at or below about 2.75 deg:** "stopped: target left the cone" during the pitch pulse, even with the head
  right on the crosshair.
- **FOV up to about 5.5 deg:** whether it stops depends on which side of the crosshair the head is.

The calibration never finishes, so no gain is cached and every press in that scene fails the same way. The stop
reason ("left the cone") also points the user the wrong way.

**Fix:** while calibrating, use max(2 × FOV, FOV + 10 deg) for the cone test, or skip it. Keep the total-turn cap.

### A5. Medium: the F5 lifetime (1.5 measured frames from the frame's start) likely drops deltas on long frames

- **Where:** `1484-1491`, `1737-1741` and `2563`.
- **The timing is a guess, but the real trace points to it.**

**Where the read probably happens.** In the trace, a value published on frame n first shows in the camera on frame
n+2. Agent 1 reads that as "taken by the game before n+1" (report section 3).

The likeliest order behind that is that the game reads the look action early in its next tick, before our
`OnFrameUpdate`. If it read the value late in tick n, the camera would most likely have shown it on n+1.

That makes the age at the read about one whole frame. The stamp is the frame's start time, and the lifetime is 1.5 ×
the smoothed frame time. So the margin is half a frame: any frame about 1.5× longer than the
average drops that frame's delta. At an uncapped 165 fps that will happen now and then.

**What follows:**

- Turning is a bit slower and less even.
- Calibration and the progress check stay right, because both count only the input the game got.
- On those frames the user's input isn't recorded (A3). A fast user flick on such a frame can give a false "camera
  jumped".

This changes the nudge path, which worked in-game with the fixed 50 ms window. F5 was my suggestion, and I set the
margin too tight.

**Fix:** apply each publish at most once per axis. The detour swaps the last applied sequence number, per axis,
against a publish counter. Keep the fixed 50 ms age cap for pauses. Then frame-time jitter can't drop a delta, and
F5's "one value used on two frames" can't happen either.

### A6. Low: the settle check ends while the look gain is still changing, so the cached gain is about 10-20% high

- **Where:** `866-873` (forward only) and `2838-2845`.
- **Measured in the real trace. The cause is a guess.**

In `docs/logs/2026-12-16-nudge-test-ZHMModLoader.log`, a constant input of 15 turned the camera less on every frame:

- yaw: 0.988, 0.980, 0.971, 0.963, 0.954, 0.945 deg;
- pitch: 0.900 down to 0.846 deg.

The frame times stayed at about 6 ms throughout. The closed loop that followed turned at 0.82-0.84 (yaw) and
0.90-0.93 (pitch) of the calibrated gain, on every frame I checked (rows 0.192 to 0.223).

So something that scales look input was still changing after the forward had settled. The most likely candidate is
the aim-in zoom.

**Effects now:**

- The loop runs about 17% softer than k says.
- The progress ratio sits near 0.85, which is inside the band.
- It also shows that the gain depends on camera state, which is what A1 needs.

**Fix:**

- Settle on the camera position as well as the forward (5 frames still), or wait at least 0.3 s from the press.
- Add the camera-to-47 distance and the render FOV to the trace rows, so the test shows what changes.

### A7. Low: the opt-in actor-type line can crash if the outfit offset is wrong

- **Where:** `819-827` and `1957-1983`.
- **Verified in source. The offsets are unconfirmed on this install.**

The first read (`m_rOutfit` at 0xFF8) is inside the `ZActor` object. The header asserts `m_nActorRuntimeId` at
0x119C, so the object is at least that large. The second read follows that pointer to +0x108.

`IsPlausiblePointer` only checks the range and the alignment. If the offset is wrong and the 8 bytes happen to look
like a user-mode address, the read can fault on unmapped memory. It is off by default and labelled "unconfirmed".

**Fix:** check the page with `VirtualQuery` (kernel32, read-only) before reading. Or say "may crash" next to the
checkbox and in test step 12.

### Note (not a finding): the F3 fix ignores one press after a release inside the panel

- **Where:** `2020-2029`.
- **Verified in source.**

To reproduce:

1. Hold right mouse.
2. Open the panel (Insert).
3. Let go while it's open.
4. Close the panel.
5. Press right mouse.

`m_AimKeyWasHeld` is still true from before the panel opened, so that press isn't a new press. A second press works.

This is the price of F3, and it's the safe side: while the panel has focus the key reads "released" whatever the
hand does, so the code can't tell a real release from a hold. Nothing to fix. Test step 9a shows it.

### What I checked, by area

**1. Earlier findings.** See section 3.

**2. The injected value is exactly zero when it should be. Nothing found beyond A1, A3 and A5.**

- **Every exit from a press goes through `StopAimbot`, which calls `ClearLookOutput` first (`3215`).** I checked
  every `m_Phase = Stopped` write. The two that bypass it (`StartAimbot` problems, `HandlePanicKey` when idle) happen
  when no output was ever published.
- **The detour blocks on its own,** on every call, when any of these is true:
  - the owner's toggle is off;
  - right mouse doesn't read held;
  - the panel has focus;
  - the stamp is 0 or older than the lifetime (`1731-1741`).
- **How each stop reaches zero:**
  - Release: at the top of the next game frame (`m_AimKeyState`).
  - Toggle off and panic key: at once, through the toggle.
  - Focus: at once.
  - Pause, menu and loading: the age cap (at most 50 ms), then the 100 ms gap stop.
  - Scene clear: zeroed in the detour itself (`1778`).
  - Target death and every other stop: `StopAimbot`.
  - Unload: detours removed under the hook lock, then the destructor clears the output.
- **In the dead zone** the value published is exactly 0. The detour returns the raw value (`1717`).
- **NaN and inf:**
  - e and g are always finite (camera and actor positions are checked, and a gain must be finite and non-zero).
  - The detour also refuses a non-finite delta.
  - The F5 lifetime is clamped to 3-50 ms, so it can't be 0 or huge. The frame-time average only takes finite
    samples from frames under 100 ms.
- **Every name other than the two chosen slots gets its raw value** (`1743-1757`). Truncated names never get here
  (`1694`).

**3. Target selection and lock. Nothing found beyond A4.**

- **Angles** use atan2(|a×b|, a·b) (`413-415`).
- **The candidate test** (`695-733`):
  - alive and finite are already checked by `CollectActors` (`997`, `1005`);
  - distance 1.5 m to the range;
  - the head at least 1.5 m beyond 47's head from the camera;
  - inside the FOV.
- **47 is excluded** by pointer equality on his spatial entity (`997`).
- **The tie relation** (within 0.1 deg, nearer wins) isn't transitive, so a run of near-ties could end up to a few
  tenths of a degree off the best. That doesn't matter.
- **The lock** happens once, after the settle check (`2838-2845`), on a fresh actor pass. A new press resets the whole
  run (`2757`).
- **Every later frame** (`748-783`, `2984-3044`):
  - finds the target by comparing live entries' addresses with the stored number, which is never dereferenced;
  - then checks alive, the 2 m step, range, too close and 2× FOV.
- **Reuse of the stored address:** a different NPC would need the same address within the same press and within
  2 m. A scene clear ends the press anyway. Acceptable.
- **Loops:**
  - `CollectActors` and `ReadLockedTarget` check `size() ≤ capacity()`. Capacity is a `constexpr` 500 from
    `TMaxArray` (`TArray.h:445`).
  - `ChooseTarget` is bounded by the frame's own count and array.
- **Candidate counts:** 0 gives "no target". 1 is picked. 500 means one `atan2` each on the lock frame and 500
  integer compares on later frames.

**4. Tracking loop. See A1, A2, A3, A5 and A6.**

- **The progress check** (Agent 1's least sure item):
  - *Does it fire when nothing is wrong?* The real trace says a fresh gain gives a ratio of about 0.85, well inside
    0.4-2.5. What could push it outside: recoil (A2), scope sway, or the camera reaching its pitch limit.
  - *Does it miss ignored input?* No. Ignored input still counts as consumed (the detour returned it), so the ratio
    goes to 0 and it stops within 30 frames. The exceptions are a hand on the mouse (A3), or an expected turn under
    0.5 deg, where there's nothing to turn anyway.
- **The dead zone** (`3154-3191`) matches D2. A walking target changes the error by more than 0.02 deg a frame (0.05
  at 10 m and 165 fps), so it never enters while tracking. That's correct.
- **The cone, total-turn and camera-jump stops:**
  - "Camera far from 47" can't fire with the camera about 4 m from 47.
  - 1 m in one frame is only reached by a cut or a teleport.
  - I found no normal path (stairs, crouch, cover, disguise) that would set them off. As far as I know, 47 can't aim
    on a ladder, and there are no vehicles to drive.
  - A crossing NPC hits the FOV + 20 total-turn cap after a few seconds, by design.
- **A cached gain after a sensitivity or mode change:** A1.
- **The order on the lock frame:** settle, lock, then target, total turn, and the phase's step, all in the same
  frame. The calibration's first drift frame belongs to it (`2916` then `3052`). The camera-jump check starts the
  frame after. Correct.

**5. Head position. Nothing found.**

- `HeadPosition` (`675-677`) is the only source.
- Selection (`708`), error and marker (`3008`, `3034`), and 47's own head point (`698`, `2928`, `3012`) all use it,
  with the same press's slider value.
- The slider stores only finite values in 1.2-1.9 (`936-945`, `AlwaysClamp`).

**6. Controls and UI. Nothing found beyond A7, plus the F3 note above.**

- **Defaults:** everything starts off (`AimAssist.h:506-558`) and nothing is saved.
- **The panic key** (`1987-2003`):
  - It is read every game frame while the aimbot is ticked.
  - It clears the toggle first. The detour checks the toggle on every call, so output stops at once. Then
    `StopAimbot` clears the output.
- **If the binding fails:**
  - The `Aimbot` box can't be ticked (`3319`), and the window says why.
  - If only `end` failed inside a block that still returns true, End does nothing. You'd have to untick by hand.
    Test step 7 shows this.
- **The "Aim at" combo:** the two other entries use `ImGuiSelectableFlags_Disabled`, and nothing reads a filter
  value. Inert.
- **The dump** copies under the lock and logs outside it.
- **`OnDraw3D`:** the aimbot marker is one short lock, one `WorldToScreen` and one `DrawText2D`.

**7. Threading. Nothing found.**

- **The detour** reads only atomics, ready slot names (which never change) and `th->m_szName`. It doesn't allocate
  and calls no game function except the original.
- **The game thread** owns `m_Aimbot`, `m_GainCache` and `m_ActorFrame`.
- **The render thread** sees copies under `m_AimbotMutex`, which is never held across a game call or ImGui
  (`3243-3258`, `3366-3369`, `3518-3526`).
- **Torn reads:** the deltas and the stamp can be read from two different publishes. Both are fresh values, and a
  clear in between gives 0. Same as the nudge review.
- **`atomic<float>::fetch_add`** for the consumed sums is fine.

**8. Regression. Nothing found that breaks the ESP, the probe or the nudge, beyond A5.**

- **ESP:** the same range test, `IsAlive` order and array order through `CollectActors` (diff of `964b029a`). The
  only change is that 47's own entity is now skipped.
- **The probe's functions** are unchanged (no diff hunks in `ReadPlayer`, `ReadCamera`, `ReadActors`).
- **The nudge** still starts on a new press with the toggle on since the previous frame. It settles, calibrates
  (now 3 drift frames per axis), runs the loop and stops the same way. Its 2 s and 15 deg limits still fit: the
  0.5 deg cap makes the in-game 7 deg pitch error take about 14 loop frames, still far under 2 s. The detour's new
  "held" gate reads our action, which is read while the nudge is ticked (`1946`).

**9. Scope and hygiene. Nothing found.**

- Only the two files changed. `CMakeLists.txt` is unchanged.
- A grep of `Mods/AimAssist/Src` for these finds nothing:
  - OS input: `SendInput`, `mouse_event`, `keybd_event`, `GetAsyncKeyState`, `GetKeyState`, `RawInput`,
    `SetWindowsHook`, `SetCursorPos`;
  - window messages: `PostMessage`, `SendMessage`;
  - memory: `WriteProcessMemory`, `VirtualProtect`;
  - network: sockets, WinHTTP, `InternetOpen`;
  - files: `fopen`, `ofstream`, `CreateFile`, `WriteFile`.
- The DLL imports only `ZHMModSDK.dll` and `KERNEL32.dll` (objdump on the built file).
- **Game-memory writes:**
  - `AddBindings` at engine start (one block, now two actions);
  - `Digital`'s cache fields in our own three `ZInputAction` members;
  - the `Analog` return value for the two chosen names.
- All 12 commits have a good SSH signature, no trailers (a grep of the bodies for co-authored, claude, anthropic,
  generated and signed-off finds nothing) and a human tone.

**10. Spec conformance.** See section 4.

I also walked the spec line by line. Everything outside the deviations matches:

- the reuse list;
- the candidate rules;
- lock on press with no re-targeting;
- every listed stop;
- the slider ranges and defaults (FOV 2-60/15, range 10-200/50, strength 0.05-0.6/0.3, head 1.2-1.9/1.65);
- the status fields, the marker and the dump fields;
- the edge-case table;
- the target-filter fallback.

## 3. Status of my earlier F1 to F7 (`aim-nudge-test.md`)

| ID | Status | Notes |
|---|---|---|
| F1 | Fixed as specified | **Pulse stops at 2 deg** (`564`). The gain comes from the input the game actually received (`548`, `594`), which is exact whatever the pulse length, so the 2 deg stop doesn't bias it. **u_ref** isn't sampled while right mouse is held (`1856`); `ReadAimKey` now also reads it while the finder is on (`1946`). **Loop clamp:** min(u_ref, 0.5/\|g\|) (`616`). The cap doesn't make the loop too slow: 0.5 deg a frame is 82 deg/s at 165 fps and 30 deg/s at 60 fps. **New issue:** the cap is only 0.5 deg if g is right (A1). **Residual:** before g is known, the first 1 to 2 pulse frames (latency) are still unbounded in degrees if u_ref is inflated. That's much less likely now that u_ref ignores aimed frames. Optional: cap the pulse at about 1 deg / (3 × 0.0645) units. |
| F2 | Fixed | **Calibration:** 3 drift frames per axis, a corrected turn, and the threshold max(0.05, 3·\|drift\|·9) (`586-599`). Drift is logged. **Tracking stop:** became D4. Its gaps are A3 (skipped with a hand on the mouse) and A1 (band too wide for stability). |
| F3 | Fixed | `2024-2026`. Expected side effect: see the note after A7. |
| F4 | Fixed | `CopyActionName` reads byte 47 only after 47 non-NUL bytes and flags truncation (`169`). The detour returns `Continue` before any lookup or recording (`1694`), so a truncated name is never matched and never claims a slot. |
| F5 | Fixed as I specified, but my margin was too tight | Lifetime 1.5 × the smoothed frame time, 3-50 ms (`1484-1491`). Lifetime and calls per frame are in both dumps. Problem: A5. Better fix: at most once per publish, plus a 50 ms cap. |
| F6 | Kept in notes | Test step 13. The block now has two actions, with the same caveats. |
| F7 | Done | Read-only `eIAKBMAim` line through `Digital` (`2007-2015`), shown only. Nothing acts on it. |

## 4. Deviations

| # | View |
|---|---|
| D1 strength 0.05-0.6 | Acceptable. Agent 1's stability numbers check out: z² − z + kρ has \|z\| = 1 at kρ = 1 (L = 2), and z³ − z² + kρ has its limit at kρ = 0.618 (L = 3). But 0.6 leaves little room: a gain about 1.7× off, or L = 3, makes it ring. With A1's fix this is fine. Otherwise consider a top of 0.5. |
| D2 dead zone in cm at the target, entered only once the error is still | Acceptable and better than the spec. I checked the degree values (0.17/0.34 deg at 10 m, 0.034/0.069 at 50 m). |
| D3 "turned away 6 frames" instead of "error grew" | Acceptable. The spec's rule would stop on every walking target. It catches a wrong sign hands-off. It doesn't catch an oscillation (A1) and is off with a hand on the mouse (A3). Recoil may trip it (A2). |
| D4 30-frame ratio instead of "error shrank under 10%" | Acceptable in principle, since it tests the link between input and camera directly. Needs A1 (band and first-window length) and A3 (user input). A2 applies too. |
| D5 more cache-drop rules | Acceptable. Each one means the number may be wrong. |
| D6 range from 47's feet, plus the head 1.5 m beyond 47 | Acceptable, and needed. I checked ρ = 1 − b/d: a target nearer the camera than the pivot has ρ < 0, and the rule keeps ρ ≥ 1.5/(b + 1.5), about 0.27 at b = 4.1. |
| D7 0.1 deg tie | Acceptable. The relation isn't transitive, which doesn't matter at 0.1 deg. |
| D8 total turn counted from the lock, pulses included | Acceptable. With small FOVs the cone test is the problem, not this one (A4). |
| D9 "vanished" includes a 2 m step | Acceptable. A cheap guard against address reuse. |
| D10 camera far, camera jumped, too close | Acceptable as backstops. The thresholds are untested. The forward-jump limit depends on recorded user input (A3, A5). |
| D11 F5 lifetime | Acceptable as a spec deviation, but see A5. |
| D12 the detour also checks "held" | Acceptable. It makes the constraint hold inside the hook. |
| D13 the look-input finder inside the AIMBOT window | Acceptable. Same code as the nudge window. |
| D14 extra status and dump fields | Acceptable and useful. Please add camera distance and render FOV (A6), and shots (A2). |
| D15 pulse turn 2.9-4.8 deg | Acceptable. It follows from F1. |
| D16 knocked-out NPCs are targets | Acceptable. The spec allows it unless the check is proven. |
| D17 "Aim at" is Everyone only | Acceptable. It's the spec's own fallback, and the read-only check line is opt-in. Putting it in the AIMBOT window rather than the probe window is fine. |
| D18 panic key read only while ticked | Acceptable. With the toggle already off there's nothing to stop. |

## 5. Claims in Agent 1's report I checked

| Claim | Result |
|---|---|
| Only `AimAssist.h`/`.cpp` changed. 12 commits, all signed, no trailers | True |
| The DLL imports only `ZHMModSDK.dll` and `kernel32.dll` | True (objdump; DLL built one second before `3585b1ee`) |
| "Each commit builds on its own" | Not checked: building isn't allowed for me |
| Section 2 line numbers (`PublishLookOutput` 2557, `FindLookDelta` 1731, `StepCalibrationRun` 541, `ComputeLookOutput` 615, `StepProgressWindow` 640, `CollectActors` 955, `UpdateAimbot` 2707, `LockTarget` 2869, `ChooseTarget` 695, `StepTracking` 3097, `CheckCamera` 2923, `UpdateLockedTarget` 2984, `HeadPosition` 675, `HandlePanicKey` 1987, and the rest) | True, all of them |
| With everything off, the detour returns `Continue` after two atomic loads | True (`1680-1685`) |
| The panic key is read only while ticked; `eIAKBMAim` only while the window is open | True |
| "`Digital` only after `AddBindings` returned true" | True for our two actions. Not true for the `eIAKBMAim` read (`2007-2015`), which has no such guard. Harmless: it's the game's own action, and the frame update only runs in play mode. |
| Each publish stores the owner, then the deltas, then the stamp. A stop stores 0, 0, then stamp 0 | True (`2557-2581`) |
| Calibration takes at most 3 + 6 + 3 frames per axis | True, plus the measuring frame |
| "Input reported on frame m counts toward the pose on m+1"; measured latency L = 2 | True. It matches the trace (published 0.072, first movement 0.085) |
| The cache is dropped on a scene clear, growth, not consumed and gain off; not used if the slots changed; not kept if the user moved during the pulses | True |
| The target is kept as a number and never dereferenced | True (`748-783`) |
| No per-frame heap allocation (game thread, detour) | True for the detour and the aimbot path. The probe path allocates, as before. |
| `m_AimbotMutex` is never held across a game or ImGui call | True |
| `Digital` writes only our own actions' `m_pkMap`/`m_iSeq` | Can't be checked from source (game code). Plausible. |
| `end` is in the exe's key-name table | True (next to `pgdn`, `del`, `ins`, `home`) |
| `ZActor.h:223` (0xFF8), `ZOutfit.h:66` (0x108), `ZActor.h:252` (0x117A), `Enums.h:1884`, `Enums.h:1354`, Editor `Actors.cpp:104-117`, `ZHM5CrippleBox.h:14-16`, `Clumsy.cpp:209-210` | True |
| ρ above about 0.27 with the 1.5 m rule; 0.2 deg is 17 cm at 50 m; 0.1 deg is about 2 cm at 10 m | True |
| k = 1 rings at L = 2; the limits with D = 2 are 0.614 and 0.149 | True (0.618 and 0.148) |
| "A cached gain 3× too small or too large triggers 'gain no longer fits' after 0.18 s" | Partly true. True with a large error at the lock. With the head near the crosshair, 3× too small is damped and never checked, and 4× too small shakes with no stop (A1). |
| "A wrong sign trips the turned-away stop after 0.04 s" | True hands-off on the axis that dominates. With a hand on the mouse, or a wrong sign on the smaller axis only, the cone or total-turn cap stops it later (A3). |
| Scratch model results (section 3) | Not checked: the scripts aren't committed. The real trace's gain drift (A6) isn't in the model. |

## 6. What I could not verify without the running game

- Whether recoil turns the camera forward we read (A2), and whether scope or precision aim changes the look gain,
  and by how much (A1). The trace only shows that the gain drifts about 17% during aim-in.
- Where in the game's tick `Analog` reads the look names relative to our frame update (A5).
- How often a hand resting on the mouse gives non-zero raw look values (A3).
- That `tap(kb,end)` fires once per press inside our block, and that adding it leaves right mouse working.
- Whether `Digital` on `eIAKBMAim` changes any game state. Clumsy's `eIAKBMCover` read is in source but has never
  run on this install.
- Cutscene camera behaviour, and whether the camera entity changes at a cut.
- That `IsAlive` goes false at once on death in the middle of a press. It is seen on corpses.
- Whether the outfit pointer at 0xFF8 is right on 3.300.1.0 (A7).
- The scratch model, and the build of each commit.

## 7. Test script additions (beyond report section 11)

For every step below, let go of right mouse at once if the view shakes, and press **Dump aimbot result to log**
afterwards.

- **4a. Fire while tracking (A2).** With the gain cached, hold on a standing NPC until it says "on the head". Fire 3
  shots, about 1 s apart, still holding. Note the status after each shot. Dump right after. A stop such as "camera
  turned away..." or "gain no longer fits" after a shot points to recoil. Note whether the view kicks visibly.
- **4b. Hand on the mouse (A3).** Repeat step 4 with your hand resting on the mouse as in normal play. In the dump,
  check "Your mouse input while it ran: tracking". If it isn't 0 without you meaning to move, A3 applies.
- **4c. Frame limiter (A5).** Do step 4 once uncapped and once with the frame rate capped at 60. Compare "calls per
  frame" in the two dumps. Clearly under 1.0 uncapped but about 1.0 capped means deltas are expiring.
- **4d. Gain drift (A6).** In the first dump of a scene, note "last 30-frame turn ratio". About 0.8-0.9 is expected
  from the nudge trace.
- **5a. Small FOV (A4).** Load a new scene. Set the FOV to 2 deg and press on an NPC right at the crosshair. Expected
  today: "stopped: target left the cone" during the calibration. Set it back to 15.
- **5b. Modes (A1).** Only after A1 is fixed, or with your finger ready to let go: get the gain cached with the
  pistol, then press with the precision-aim key held, or with a scoped rifle, on an NPC 30 m or more away. Then go
  back to the pistol and press again. Note any shake, the stop reason and the ratio.
- **5c. Options (A1).** Pause, change mouse sensitivity in the options, resume and press. Note whether it stops with
  "gain no longer fits" and whether the next press measures again. Same for invert Y: expect a stop, then a new
  measurement.
- **9a. Panel release (F3 note).** Hold right mouse, press Insert, let go while the panel is open, close it, press right
  mouse once. Expected today: nothing starts until a second press.
- **12a. Actor type (A7).** Tick "Check actor type read" only after a save, since it may crash if the offset is
  wrong.
