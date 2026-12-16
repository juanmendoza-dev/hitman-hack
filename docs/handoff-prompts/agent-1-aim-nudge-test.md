# You are Agent 1 (implementer): the aim "nudge test" (look-input finder + bounded nudge)

HARD CONSTRAINTS, read first:
- Offline / single-player only. Never touch online features (Elusive Targets, leaderboards, server-side progression,
  anything that talks to the game's servers).
- No game-file or save modification outside the SDK's normal mechanism.
- Never install into the game folder. Build output stays in the build folder.
- Never push the SDK clone (its `origin` is upstream, someone else's repo). Commit to a local branch only.
- **No OS-level input.** No SendInput, mouse_event, raw input, Windows hooks or drivers. The aim is changed only by
  adding to the value the game's own `ZInputAction::Analog` returns (an SDK hook), for chosen look action names.
- **No writes to game memory.** The only change to game behaviour is the returned `float` of that one hook, and only
  while the user holds right mouse with the nudge toggle on. Never build or enable `Mods/Hitmen` (networked).
- Everything new is **off by default**. With every toggle off the detour must return at once and change nothing.

## Role and stakes

You own the C++ for the AimAssist mod (an internal DLL for HITMAN World of Assassination, built on ZHMModSDK). You
are building a **test**, not the aimbot: a small extension of the probe window that answers whether turning the
player's aim by adjusting the game's mouse-look input works on 3.300.1.0. Agent 2 will review it afterwards because it
adds a hook detour that changes input values. In an injected DLL a null or dangling pointer crashes the game silently
and a stuck input value would keep turning the camera, so null-check everything, bound everything, and make every
stop condition below actually stop. You have no memory of earlier work: read the files first.

## Environment

- SDK clone: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`. Create branch `aimtest` from the current
  `esp` tip (base `a3e3621f`, game 3.300.1.0) and commit there, small logical commits. Files you may touch:
  `Mods/AimAssist/Src/AimAssist.h` and `AimAssist.cpp` only, unless you need one more file in `Mods/AimAssist` (say why).
- Notes repo: `C:\Users\superCookie\Desktop\hitman hacks`. Read first, in order: `PROJECT.md`,
  **`docs/specs/aim-apply-research.md` (this is your spec: section 5 is the design, section 4 the math, section 2 the
  hook's source lines)**, `docs/reviews/box-esp-impl.md` (your own earlier report and test-script style),
  `docs/reviews/actor-camera-probe-impl.md` (camera conventions, sections 3, 4, 9), `docs/specs/box-esp.md`.
- Build (Git Bash): `PATH="$HOME/.cargo/bin:$PATH" RUSTUP_TOOLCHAIN=nightly cmd //c "C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\build-aim.bat"`.
  Expect `BUILD OK` and zero `warning C` lines from the mod's own code.
- Game: 3.300.1.0, Z is up, units are metres, camera forward = -ZAxis of the raw camera transform. Do not run the game.

## Tasks

Implement spec section 5 exactly, parts 1 and 2. Check every file:line it cites in the real source before you use it
(the spec's author did not compile anything). Report any citation that is wrong.

1. **Part 1, "Find look inputs" (read-only).** One detour on `Hooks::ZInputAction_Analog`, added once at plugin init the
   way FreeCam and Player do (`FreeCam.cpp:115`, `Player.cpp:30-36`), gated by an atomic flag. Flag off: return
   `Continue` immediately. Flag on: call the original, record, return the **same** value (`HookResult<float>(
   HookAction::Return(), value)`, the pattern at `Player.cpp:676-693`). Record in a fixed 64-slot table (printable
   ASCII only, at most 47 bytes of `th->m_szName`, null-check `th` and the name), with calls per frame and peak
   |value| over the last second. No heap allocation per call. Probe-window list, highlight the SDK-history names,
   a "Dump look inputs to log" button, and the **u_ref** measurement (typical per-frame |value| of the horizontal
   look name while the mouse moves slowly). Thread safety: the detour thread is unknown, so the table needs a plain
   atomic or short-lock design, and no game call or ImGui call from inside the detour.
2. **Part 2, "Nudge test" (bounded).** Toggle in the window, horizontal and vertical action-name combo boxes filled
   from part 1 (default to the two `eIAKBMLook*` names if seen; unusable until both are chosen).
   - **Trigger: toggle on AND right mouse held.** Read the button through the SDK binding mechanism: add our own
     action with `ZInputActionManager::AddBindings` in `OnEngineInitialized` as FreeCam does (`FreeCam.cpp:136-147`),
     bound to `hold(ms,mb2)`, read with `ZInputAction_Digital`. Show "aim key held: yes/no" live in the window.
     Spec section 5 says it is unproven that this binding sees the button without taking it from the game. If you
     can't make it work from source, **do not guess a different input route**: implement the game-aim-action fallback
     only if the spec's name (`eIAKBMAim`, `Enums.h:8822`) exists in the enum, else stop and report.
   - On press: wait for the aim-in camera move to settle (forward changes < 0.05 deg per frame for 5 frames, at most
     0.5 s), then target P = C + 10 m along the current forward turned 5 deg right and 3 deg up. Draw an "x" marker
     at P. One nudge per press.
   - Calibration: 6 frames of u = 0.5 x u_ref horizontal only, then vertical only, then closed loop with k = 0.3
     and |u| <= u_ref (spec section 4: g_yaw and g_pitch measured, not assumed; wrap the yaw error).
   - **Compute on the game thread, publish through atomics, the detour reads only atomics and the action name.**
     The published delta expires after about 50 ms without a fresh frame update.
   - **Stops by itself:** both errors under 0.3 deg, 2 s elapsed, total turn over 15 deg, error growing 6 frames in
     a row, calibration pulse moves the camera under 0.05 deg ("look input not consumed").
   - **Stops at once:** right mouse released, toggle off, SDK UI focus (Insert), pause, menu or loading (frame
     update stopped, the 50 ms expiry), scene clear, plugin unload. After any stop the detour adds exactly 0.
   - Show and dump: names used, g_yaw, g_pitch, frames to converge, final error, largest overshoot, calls per frame.
3. **Write the report** `docs/reviews/aim-nudge-test-impl.md` (same structure as `box-esp-impl.md`): commit range,
   what was built, every deviation from the spec and why, how each stop condition is implemented, the cost per
   frame, what is untested, and the **in-game test script for the user** (spec section 5, steps 1-7 and the results
   table, adjusted to what you actually built). Commit and push the notes repo (`juanmendoza-dev/hitman-hack`,
   branch `main`) with a short human-sounding message and no AI attribution trailer.

## Behaviour that must not change

The probe window and its code paths, the box ESP (defaults off, 60 m, red, F11 behaviour, thread split and locking),
NaN-safe comparisons, loop bounds from real array sizes. The new hook must not change any value for any action
other than the two chosen names, and only while a nudge is active.

## Stop conditions

Stop and tell the user (don't guess) if: the hook or binding API doesn't match the spec and you can't resolve it from
source; the right-mouse binding can't be made without taking the button from the game (say what you found);
anything would need OS-level input, a disassembler, or the running game; or anything touches online features.

## Definition of done

- Branch `aimtest` builds clean (`BUILD OK`, zero new warnings), committed locally, **not installed, not pushed to the
  SDK origin**.
- Report written and pushed to the notes repo; summary in your final message: commit range, deviations, what is
  untested, and the one thing you are least sure about.

HARD CONSTRAINTS again: offline only, no OS input, no game-memory writes, off by default, no install, no SDK push.
