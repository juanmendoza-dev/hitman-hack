# Aim nudge test: review (Agent 2)

Date: 2026-12-16. Reviewed `git diff cfaf2fb9..1d783e49` (`esp..aimtest`) in the SDK clone against
`docs/specs/aim-apply-research.md` (section 5 design, section 4 math) and Agent 1's report
`docs/reviews/aim-nudge-test-impl.md`. Line numbers are at `1d783e49`. Nothing was built, installed or run. The SDK
clone was only read.

The range matches the branch. `aimtest` is at `1d783e49`, and the four commits are `423b5e85`, `fcf0d53d`, `39250ba0`
and `1d783e49`. The diff touches only `Mods/AimAssist/Src/AimAssist.h` and `AimAssist.cpp` (+1433, -1).

## 1. Verdict

**FIX THEN OK.** I found no Critical or High issue: no crash path, no data race in the detour, no path that leaves
the delta on, and no unbounded turn. Two Medium items should be fixed before part 2 is run:

- F1: there is no hard cap, in degrees, on how fast the test can turn the view.
- F2: "look input not consumed" can be hidden by the camera's own drift, so the test could misread its own result.

The Lows can ride along.

**Is it safe to install this build and run part 1 only before the fixes? Yes.**

- **The detour.** With "Nudge test" never ticked, the detour can't change any value. `m_NudgeOutputTicks` only
  becomes non-zero in `PublishNudgeOutput`, and that only runs inside an active nudge, which needs the toggle. With
  "Find look inputs" ticked, the detour calls the original once and returns the same value. It reads `th->m_szName`
  with a 47-byte bound, as FreeCam's `Digital` detour does on every call and as the SDK itself did on `Analog` from
  2022 to 2023.
- **The binding.** The only thing live with every toggle off is the `AddBindings` call at engine start.
  - It has never run on this install: `mods.ini` lists only AimAssist, and no shipped mod binds a mouse button
    through `AddBindings`.
  - Its writes go to `ZInputActionManager` fields that sit before `m_bEnabled`. The SDK already writes `m_bEnabled`
    on every window message (`ImGuiRenderer.cpp:1366`) in every session the user has run, so that layout is very
    likely right.
  - Worst case: a crash at start, or right mouse no longer aims. Restoring the backed-up `AimAssist.dll` undoes both.
- **Part 2 before the fixes** is bounded (about 15 to 20 degrees at most, within 2.5 s of the press). It won't crash
  or leave the camera turning, but its result could mislead (F2).

## 2. Findings

| ID | Severity | File:line | Failure scenario | Fix |
|---|---|---|---|---|
| F1 | Medium | `AimAssist.cpp:1246`, `1299`, `1797-1803`, `1879-1883` | **Verified in source.** u_ref has no upper bound, and nothing caps the turn in degrees. It is the median of the last 128 sideways frames recorded while "Find look inputs" is on and "Nudge test" is off. That window includes test step 3, where the user holds right mouse and aims normally, and any play with the finder left on. If more than 64 of those frames are normal aiming, u_ref becomes the user's aiming speed, not their slow hand. The calibration pulse then sends 0.5·u_ref per frame for 6 frames before any gain is known. Example: at 5 deg of turn per u_ref, the yaw pulse turns 2.5 deg per frame. The 15 deg check (`1742-1747`) only fires after the camera has turned, and 1 to 3 queued frames still land after the stop. Result: a snap of about 15 to 22 deg in about 0.1 s. Bounded, but against the spec's "can't turn faster than the user's own slow hand". | During a pulse, stop sending once that axis has turned 2 deg, and compute g from the input actually sent. In the closed loop, clamp `u` to `min(u_ref, 0.5 deg / |g|)`. Optionally, stop sampling u_ref while the aim key is held. |
| F2 | Medium | `AimAssist.cpp:1764-1771`, `1807-1832` | **Logic verified in source. Whether the aimed camera drifts is a guess.** The settle check looks only at the forward vector (5 frames under 0.05 deg each, or 0.5 s after the press). The "not consumed" test asks whether the camera turned at least 0.05 deg over 9 frames, with no control for turn the game makes by itself. Example: an aim-in move still running at 0.04 deg per frame (it passes the settle check), or cut off by the 0.5 s cap, or aim sway. That alone turns the camera 0.36 deg over the 9 frames, so the check passes even if our input is ignored. Then g = drift / input: garbage, sign included. In the loop, the input still does nothing, so the error either drifts up ("error grew 6 frames", which the result table reads as "gain or sign came out wrong") or sits there until "2 s elapsed" (read as "turning works but slowly"). Either way, "A is out" gets reported as "A works, needs tuning", and that is the one question this test exists to answer. | Hold 0 for 3 frames before each pulse and measure the drift per frame. Subtract it from the pulse turn, and call it "not consumed" unless the corrected turn is at least `max(0.05, 3·|drift over 9 frames|)`. Add a loop stop: "error shrank under 10% in 30 loop frames: input not consumed in loop". Log the drift. |
| F3 | Low | `AimAssist.cpp:1625-1629`, `1643` | **Guess:** assumes `Digital` reads "released" while the SDK panel has focus. Agent 1's code assumes the same (`437-439`). Hold right mouse, open the panel with Insert (the nudge stops), close it while still holding. While focused, the key read "released", so `m_AimKeyWasHeld` went false. The first frame after closing sees a new press, and a nudge starts without one. Spec: "One nudge per press". Bounded like any nudge. | Don't update `m_AimKeyWasHeld` while `s_HasFocus` is true. A real release must happen before the next start. |
| F4 | Low | `AimAssist.cpp:95-117` | **Verified in source.** Names longer than 47 characters are cut to 47, so two actions that share the first 47 characters compare equal, and the delta goes to both. This is a prefix match, not an exact match. The known look names are 18 to 30 characters, so it is unlikely. | In `CopyActionName`, mark the copy as truncated if byte 47 isn't NUL. Never claim a slot for, or match, a truncated name. |
| F5 | Low | `AimAssist.cpp:1144-1148` | **Guess (threading and call order unknown).** A published delta stays "fresh" for 50 ms and is added to every call of the name in that window, whatever the `controllerId`. That matches a real mouse only if each game-thread frame update is followed by exactly one frame of `Analog` reads. After a 20 to 50 ms hitch, or if `Analog` runs on another thread at its own rate, one published value is used on 2 or 3 consumer frames. So per game-thread frame the cap is not u_ref but up to about 3·u_ref, and a hitch during a calibration pulse inflates g. Calibration absorbs a stable call ratio, but not a one-off. | No change needed for this test. Check that "calls per frame" in the dump is stable. For the aimbot, tie the window to the measured frame time (about 1.5 frames) instead of a fixed 50 ms. |
| F6 | Low | `AimAssist.cpp:862-868`, `876-887`; SDK `Hook.h:79-102`, `ModSDK.cpp:1130-1135` | **Verified in source; effects in the game unknown.** These show up only with a mod unload or live reload, or with an SDK-wide pattern. (a) A live reload runs `OnEngineInitialized` again, which adds a second `AimAssistInput` block and grows `BindMem` again. What the game does with a duplicate block is unknown. FreeCam and Noclip have the same pattern. (b) The hook's SRW lock is held shared while our detour calls `CallOriginal` (only with the finder on or a nudge running). If the game's `Analog` ever re-enters itself while a mod load or unload is waiting for the exclusive lock, it deadlocks. Player's `FireProjectiles` detour has the same pattern. (c) The existing `UnregisterFrameUpdate` vs in-flight `OnFrameUpdate` race on unload (box ESP review). | Keep the rule "don't unload or reload AimAssist mid-session" in the test notes. Nothing to change for this test. |
| F7 | Low | `AimAssist.cpp:882-884` (D11) | **Can't be decided from source.** The `hold(ms,mb2)` binding is live from engine start with every toggle off. FreeCam's `mb2` is in a binding string the game generates (`FreeCam.cpp:615-631`), not in `AddBindings`, so there is no precedent for a mouse button added this way. If it steals right mouse from the game, aiming breaks with this DLL installed. The test script only checks it at step 3, after the finder has been used. | Test it first (section 6, step 0). For the aimbot, a read-only check of the game's own `eIAKBMAim` through `Digital` with a local `ZInputAction` needs no `AddBindings`, writes no game memory and can't take the button. Clumsy does this with `eIAKBMCover` (`Clumsy.cpp:209-210`, built). Worth adding as a second "aim held" line in the next build. |

### What I checked, by category

1. **Detour safety with everything off. Nothing found.**
   - The first branch (`1099-1104`) is two acquire loads, then `Continue`. Each flag is read once per call.
   - The detours are added in `Init()`, which `ModSDK::OnModLoaded` calls after construction and before
     `OnEngineInitialized` (`ModSDK.cpp:1131-1135`). By then every member is initialised and both flags are false.
   - Unload is safe. `Hook::Call` holds the hook's SRW lock shared from before the first detour until after ours
     returns (`Hook.h:79-99`; on our `Return` path the unlock at `:92` comes after the return).
     `RemoveDetoursWithContext` takes it exclusively (`HookImpl.h:290`). `UnloadMod` calls that before `delete` and
     `FreeLibrary` (`ModLoader.cpp:345`, `357-359`). So no thread can be in, or about to enter, our detour when the
     object, its atomics or the DLL's static tables go away.
   - The signature `Hook<float(ZInputAction*, int32_t)>` (`Hooks.h:173`) matches `AimAssist.h:220`.
     `CallOriginal` once, then `HookResult<float>(HookAction::Return(), v)`, is the `FireProjectiles` pattern
     (`Player.cpp:695-715`). No double call.
   - No other mod in the SDK detours `Analog` (grep), so returning `Return` skips nobody.
2. **Detour data handling. Nothing found beyond F4.**
   - `th` and `m_szName` are null-checked (`1106-1108`). The copy stops at the first NUL or at 47 bytes, with no
     `strlen`.
   - Slot claim (`1192-1227`): Empty, then Writing by compare-exchange, then Ready by release store. Readers
     acquire-load. A slot in Writing ends the search, so there are no duplicates and no gaps. The harvest and the UI
     stop at the first slot that isn't Ready (`1265`, `1495`, `1571`). Ready names never change. A full table only
     sets a flag.
   - Inside the detour: no heap, no ImGui, no game call except `CallOriginal`, and `steady_clock::now`.
   - Every field the detour touches is atomic.
   - `m_NudgeMutex` is taken only on the game and render threads, and never across a game call. The marker releases
     it before `WorldToScreen` (`2020-2030`). It can't deadlock with the mod loader's lock.
3. **Injected value. Nothing found that leaves a delta on.**
   - Any name other than the two picked slots gets its raw value (`1124-1125`).
   - Every exit from an active phase goes through `StopNudge`, then `ClearNudgeOutput` (`1906-1908`). Every active
     frame after settling publishes again, so a stale "fresh" stamp can't survive.
   - Stop timing:
     - Toggle off and SDK focus: at once, in the detour (`1140`).
     - Pause, menu, loading: 50 ms expiry (`1144-1148`), then the 100 ms gap stop (`1618-1619`).
     - Scene clear: at once (`1168-1173`).
     - Unload: our detours are removed.
   - Right mouse released: the next game-thread frame, because the detour can't read the key. That allows at most
     about one frame (under 50 ms) of the last delta. Acceptable; the spec's "at once" can't mean more from a
     detour.
   - NaN: `std::clamp` passes a NaN through and the publish would store it, but the detour's `isfinite` check
     (`1130`) blocks it. In practice e and g are always finite: the pose is checked finite, and |g| ≥ 0.05 / (3·u_ref).
     The growth check can't trip on NaN; the 2 s stop is the backstop.
4. **Right-mouse binding. Nothing found beyond F6 and F7.**
   - The constructor does member initialisation only (`AimAssist.h:288`). `AddBindings` runs in
     `OnEngineInitialized` after null checks on the three globals it dereferences (`882-884`).
   - `Digital` is called only if the binding was added, and only while the window is open or the toggle is on
     (`1334-1335`). So a null input manager can't be read, and with the window closed and the toggles off the action
     is never read.
   - It runs twice only on a live reload (F6).
5. **Math. Nothing found.**
   - Yaw and pitch come from the raw camera matrix (`343-388`). Target and errors: `392-422`.
   - Sign of "right": facing +X with Z up in a right-handed frame, right = (0, -1, 0), so ψ_R = -90 deg. Then
     `wrap(ψ_R - ψ) < 0`, which puts the target at ψ - 5 deg, to the right. That agrees with the spec's derived
     "turning right lowers ψ", but the code reads the side off the camera's own X axis instead of relying on it.
   - "3 deg up" raises the elevation toward +Z.
   - `WrapDegrees` is `remainder(a, 360)`, so its range is [-180, 180] instead of (-180, 180]. Harmless.
   - The gain is measured with its sign after 3 zero frames. k = 0.3. The clamp is ±u_ref. The division is safe
     because |turn| ≥ 0.05 deg.
   - The validity checks cover a finite matrix, both axis lengths, roll, pitch and |d|.
   - Everything is computed on the game thread from a fresh `GetCurrentCamera` read each frame.
6. **State machine. Nothing found beyond F3.**
   - A start needs a new press, the toggle on since the previous frame, and no SDK focus (`1626`, `1643`).
   - Starting while active is impossible: the `s_WasActive` branch (`1635`) comes before the start branch.
   - Settling ends on 5 stable frames or 0.5 s (`1770`). Each calibration axis takes 9 frames, then the
     measurement.
   - "Not consumed" (`1825-1832`) and "error grew" (`1872-1875`) both call `StopNudge`.
   - A release in any active phase stops the run (`1636-1638`). It goes to "stopped", not "idle", with the delta at
     0. The "x" goes away on the next frame without the button.
7. **u_ref. See F1.**
   - The 2x test (`1299`) is sound for what it is for.
   - On the one frame the vertical name is first auto-picked, the test isn't applied yet: the slot index is loaded
     at `1244`, before `ChooseDefaultName` runs at `1280`. Harmless.
   - u_ref can't be 0 at a start (`1678`). A tiny u_ref gives a false "not consumed", which Agent 1's result table
     covers.
8. **Spec conformance.** See section 3.
9. **Regression. Nothing found.**
   - The shared functions only gain calls: at the top of `OnFrameUpdate` (`907-908`), the focus store and window in
     `OnDrawUI` (`1005`, `1011-1013`), the marker in `OnDraw3D` (`1073`), a menu button (`898-900`), and `Init`.
     The probe and ESP function bodies are unchanged (diff hunks).
   - Cost with everything off: the harvest loop exits at slot 0, `ReadAimKey` returns without calling `Digital`,
     and there is one `m_NudgeMutex` lock with a copy of about 150 bytes per game frame. The render thread takes one
     lock per frame in `DrawNudgeMarker`. Negligible.
   - Cost with "Find look inputs" on: not measured (section 6, step 1a).
10. **Scope and hygiene. Nothing found.**
    - Only the two files changed. `CMakeLists.txt` is unchanged and there is no new dependency.
    - A grep of `Mods/AimAssist` for `SendInput`, `mouse_event`, `GetAsyncKeyState`, `GetKeyState`, `RawInput`,
      `SetWindowsHookEx`, `keybd_event`, `PostMessage` and `SendMessage` finds nothing. Neither does a grep of the
      diff for sockets, HTTP, file APIs, `WriteProcessMemory` or `VirtualProtect`.
    - The built DLL imports only `ZHMModSDK.dll` and `kernel32.dll`.
    - No file writes except `Logger`.
    - Game-memory writes: `AddBindings`, plus `Digital`'s writes into our own `ZInputAction`. Nothing online.
    - All four commits are signed (`G`), with no trailers and a human tone.

## 3. Spec deviations

| # | View |
|---|---|
| D1 separate window | Acceptable. It keeps the probe untouched, and the actor scan doesn't run during the test. |
| D2 read the key while the window is open or the toggle is on | Acceptable. It is better than the spec: with the window closed and the toggles off, our action is never read. |
| D3 3 zero frames per axis | Acceptable, and needed. Without them, latency biases the gain low and the yaw tail leaks into the pitch pulse. It doesn't remove the drift problem (F2). |
| D4 median of the last 128 sideways frames, at least 30 | The statistic is fine. What it samples is too broad (F1). |
| D5 last full one-second window | Acceptable. |
| D6 slot on the first non-zero value | Acceptable. Calls per frame undercount until the first non-zero value, which doesn't matter. |
| D7 50 ms expiry plus the 100 ms gap stop | Acceptable, and needed for test step 6. |
| D8 2 s and 15 deg counted from the end of settling | Acceptable. The longest run from the press is 2.5 s. |
| D9 growth check in the closed loop only, on hypot | Acceptable. Hypot can hide one axis diverging while the other converges, but 15 deg and 2 s back it up. |
| D10 scene-clear detour | Acceptable. It touches atomics only, and it is the same pattern as FreeCam, Player and Noclip. |
| D11 `AddBindings` at engine init | Acceptable for this test, but it means the DLL is not fully "off by default" (F7). Check it first. |
| D12 extra outputs and a per-frame trace | Acceptable and useful. The trace is how F2 can be spotted by hand. |
| D13 cyan "x" | Acceptable. |

Spec lines with no D number:

- **"Part 2 never injects more than u_ref per frame"**: the cap is per call. Per game-thread frame it can be up to
  about 3·u_ref (F5).
- **"So the test can't turn faster than the user's own slow hand"**: not enforced (F1).
- **"Stops at once when right mouse is let go"**: it stops on the next game-thread frame (see section 2, item 3).
  Acceptable.
- **"One nudge per press"**: the focus path breaks it (F3).
- The pickers list every name recorded so far, not only those seen in the last second. Fine.

Everything else in section 5 parts 1 and 2 matches:

- Gating, null checks, the 47-byte printable copy, the 64 fixed slots, the 8 SDK-history names, both dump buttons.
- Default names, the trigger, the live "held" line.
- The settle rule, target P, the marker, the pulse sizes, k and the clamp.
- Every listed stop and every listed output.
- All toggles off by default (`AimAssist.h:267-268`, `295`).

## 4. Claims in Agent 1's report I checked

| Claim | Result |
|---|---|
| With both toggles off, the detour returns `Continue` after two atomic loads | True (`1099-1104`) |
| `UnloadMod` removes the detours under an exclusive lock that waits for calls in flight, before deleting the plugin | True (`ModLoader.cpp:345`, `HookImpl.h:290`, `Hook.h:79-99`) |
| A call past its stamp check can still add the last delta once | True, and the value is at most u_ref |
| NaN never claims a slot or becomes a peak | True (`fabs(NaN) > 0` and `NaN > x` are false) |
| A non-finite delta is never added | True (`1130`) |
| No duplicate slots and no gaps | True (claim protocol above) |
| The harvest stops at the first empty slot; `Digital` isn't called unless the window is open (or the toggle is on) | True |
| `AddBindings` writes the bind-memory counter, the current block, the tree and the sequence number | True (`ZInputActionManager.h:10-29`) |
| `Player.cpp:676-693` is the void `RecoilWeapon` detour (677-693), and the value-returning pattern is `FireProjectiles` 695-715 | True |
| `Player::Init` is lines 20-38, with the `AddDetour` calls at 21-37 | True |
| `Hooks.h:173`, `Hooks.cpp:210-215` and `Functions.cpp:76-81` share one pattern | True |
| `eIAKBMAim` is at `Enums.h:8822`, value 196 | True |
| `FreeCam.cpp:628` is `ActivateRotate=hold(ms,mb2)`, and `:68` is "RMB" | True. FreeCam's `mb2` is in a game-generated binding string, not `AddBindings` (Agent 1 says so in section 8) |
| `ImGuiRenderer.cpp:1366` sets `m_bEnabled = !s_HasFocus` | True |
| Only the two files changed, +1433 / -1; commits signed, no trailers | True |
| The DLL imports only `ZHMModSDK.dll` and `kernel32.dll` | True (objdump on the built DLL). Its kernel32 imports include `VirtualProtect`, which comes from the static CRT (`/MT`, `CMakePresets.json:45`): Noclip, QuickSave, FreeCam and Clumsy import it too, and no AimAssist source mentions it |
| "Ticking the toggle while holding, or holding through a pause, starts nothing" | True for both. Incomplete: holding through SDK focus does start one (F3) |
| "u_ref ... frozen during the test", "can't turn faster than a slow hand" (via the spec) | Frozen: true. Slow hand: not guaranteed (F1) |
| With F11 hiding the UI while focused, nudges stay blocked; hidden while unfocused, they run but the "x" isn't drawn | True. A stale `m_UiHasFocus` only blocks. Insert makes the UI visible again (`ImGuiRenderer.cpp:1305`), so focus can't be gained while `OnDrawUI` is skipped |
| The binding block may point into the unloaded DLL's string | Unverified. Tokens are copied into `acVal[64]` and `BindMem` grows by `strlen`, which suggests the game copies the text. Not a finding |

## 5. What I could not verify without the running game

- Whether the look names still reach `Analog`, how often per frame, on which thread, and whether that is before or
  after our frame update.
- The gain, its sign, any game-side smoothing, and whether the hero look value is a per-frame delta.
- Whether an `AddBindings` action on `hold(ms,mb2)` sees right mouse during play, and whether it leaves the button to
  the game (F7).
- Whether `Digital` reads "released" while `m_bEnabled` is false (F3 rests on it, and so does Agent 1's ordering in
  `FindNudgeStopReason`).
- Whether the aimed pistol camera turns by itself with the mouse still: the aim-in tail or sway (F2).
- Whether the game's `Analog` ever calls itself through the hooked entry (F6b).
- What the game does with a duplicate binding block, and whether it keeps pointers into our DLL after an unload.
- Frame cost with "Find look inputs" on.
- That `AddBindings`' parse functions behave on 3.300.1.0. Their patterns resolve uniquely (`docs/version-check.md`
  re-scan), but nothing on this install has called them yet.

## 6. Test script additions (beyond report section 11)

0. **Before step 1, with nothing ticked and the panel closed:** draw the pistol, hold right mouse and fire once.
   47 must aim and shoot as usual. This is the only part of the mod that is live with every toggle off (F7). If 47
   doesn't aim, quit and restore the backed-up DLL.

1a. In step 1, note the frame rate just before and just after ticking "Find look inputs" (any on-screen fps counter).
    Report both numbers.

1b. Untick "Find look inputs" right after step 2 (the dump), so the aiming in step 3 doesn't feed u_ref (stopgap for
    F1). Before arming, compare u_ref with the horizontal name's peak in the list: u_ref should be well below the
    peak. If it is close to the peak, redo step 1 with a slower hand.

4a. In step 4, after each nudge, press **Dump nudge result to log**. Paste the whole trace, settle rows included:
    they show whether the aimed camera turns by itself with the hand off the mouse (F2).

4b. If the result is "2 s elapsed" or "error grew 6 frames in a row", check the trace before believing it. If camera
    yaw and pitch barely change across the closed-loop rows while "added" is non-zero, read it as "look input not
    consumed", not as slow or wrong-signed turning.

5a. Insert mid-turn: hold right mouse and press Insert while the view turns. It must stop ("stopped: SDK UI has
    focus"), and nothing turns while the panel is open. Close the panel while still holding. Expected today: a new
    nudge may start without a new press (F3). Report whether it did.

6a. Alt-Tab mid-turn while holding right mouse, then come back: nothing turns, and nothing starts until a new press.

7a. Don't unload or reload AimAssist from the SDK mod menu at any point (F6).
