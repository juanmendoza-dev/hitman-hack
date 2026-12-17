# You are Agent 1 (implementer): aimbot "hard lock" (faster lock-on, mouse can't pull it off the head)

HARD CONSTRAINTS, read first:
- Offline / single-player only. No online features. Never build or enable `Mods/Hitmen`.
- No OS-level input (no SendInput, mouse_event, raw input, hooks, drivers). The only way the view changes is the
  `float` the game's own `ZInputAction::Analog` returns for the two chosen look names (the hook we already have).
- No game-memory writes beyond what exists (the `AddBindings` call, the hook's return value).
- Never install into the game folder. Never push the SDK clone (its `origin` is someone else's repo). Commit locally
  on branch `aimbot` (continue from `d94a2038`), small commits, build before each (`BUILD OK`, zero `warning C`).
- Everything stays off by default. Don't run the game. No unconfirmed offsets.
- Do only what is asked below. No refactors.

## What the user saw (first in-game test of the aimbot, 2026-12-17)

1. **Big delay.** After holding right mouse it takes a long time to lock on to the head.
2. **The mouse still moves the view.** While locked, the user can still swing the view left and right with the mouse.
   They want it to stay on the head even if they move the mouse left-right like crazy.
(They also noted it works through walls. That is expected: no line-of-sight check in v1. Leave it.)

## Likely causes (check each in the code, don't assume)

Delay, look for all of these and measure each one in the scratch model:
- Settle wait before locking (A6 fix: at least 0.3 s, plus waiting for camera distance and render FOV to stop moving).
- The first press of a scene runs the gain twitch (calibration, drift frames, pulses) before any turning.
- Strength capped at 0.6 and k about 0.3 per frame, plus the **0.5 deg per frame cap** from the F1 fix, plus the
  dead-zone entry rules. A 60 to 90 deg turn at 0.5 deg a frame is over a second by itself at 165 fps, longer at 60.
- Any other waits (progress-check windows, shot grace).
Mouse still moves the view: the aimbot **adds** its delta to the user's own look value, so the user's input competes
with a loop that only corrects a fraction of the error per frame.

## Goals

1. **Hard lock mode.** While a lock is active (right mouse held, aimbot ticked, target locked, loop running), the look
   value the game reads for the two chosen names is **our computed value only**: the user's own mouse value for
   those two names is replaced, not added to. When there is no lock (no target, stopped, released, toggle off, panic
   key, SDK panel focused, menu), the hook must return the user's value untouched, exactly as today. Add a UI
   tickbox "Hard lock (ignore my mouse while locked)", **default ON for the aimbot** (the user asked for it), with
   the old additive behaviour as the unticked option. The nudge test keeps its additive behaviour.
2. **Faster lock-on.** Cut the time from press to "on the head" as far as is safe:
   - With a cached gain, don't wait for the full settle before turning. Lock and start turning as soon as the
     press is seen and the camera is usable (keep only what is needed for safety; say what you kept and why).
   - Replace the fixed 0.5 deg per frame cap on the tracking loop with a speed limit in deg/s, user slider
     "Lock speed" (default high, for example 720 deg/s; range sensible, max stated in the report), applied after the
     gain is known and measured. Calibration pulses keep their small caps (F1).
   - Raise or remove the strength 0.6 ceiling only if the model shows the loop stays stable with the measured
     latency of 1 to 3 frames. A proper approach for a hard lock: compute the input that closes the error in one or
     two frames using the measured gain and latency, with a damping term, rather than a fixed small fraction. Pick
     what the model shows is stable, and give numbers (time to within 1 deg and to within the dead zone, for 5, 30, 90 and 180 deg
     starting errors; still and walking targets at 10 m and 50 m; latency 1 to 3 frames; 60 and 165 fps).
   - The first press of a scene still needs the gain twitch. Keep it as small and quick as it can safely be, and
     say how long it takes now.
3. **Keep every safety stop**: right mouse released, toggle off, End, SDK panel focus, pause/menu/loading, scene
   clear, target dead or gone, loss-of-control stops, oscillation stop (A1), progress check, recoil grace (A2), total
   turn cap (make it sensible for fast locks: say what you chose). With hard lock the user's mouse is ignored for the
   two look names, so **the "your mouse input while it ran" bookkeeping and the checks that depend on it (A3) must
   still be correct**: the checks should use what was actually applied, and a user who is ignored must not trip
   "not consumed" or "turned away". Think this through and state it.
4. **User must always be able to get control back at once**: releasing right mouse or pressing End restores the
   user's own value on the very next call. No path leaves the user's input replaced after a stop. Same for the
   hook being compiled in with everything off: still returns `Continue` after two atomic loads.
5. Update the in-game test script in `docs/reviews/aimbot-impl.md` (new section "Hard lock"): time from press to on
   the head (user times it roughly, and the dump shows frames), swing the mouse left-right hard while locked: view
   must stay on the head; untick Hard lock: old behaviour; release and End: mouse works immediately; Lock speed
   slider low and high; first press of a scene versus cached; walking NPC; fire while locked (recoil); hand-on-mouse.
6. Report section "Hard lock": commit range, what changed per goal, the model numbers, deviations, what is
   untested, the one thing you are least sure about. Commit and push the notes repo (`juanmendoza-dev/hitman-hack`,
   `main`), short human-sounding message, **no AI attribution or `Claude-Session:` trailer**, signed, never
   force-push.

## Stop conditions

Stop and tell the user (don't guess) if: replacing the value can't be done safely inside the existing hook; the
design would need OS input, an unconfirmed offset, a disassembler, or the running game; anything touches online features.

## Definition of done

Branch `aimbot` builds clean with the commits local, not installed, not pushed to the SDK origin. Report pushed.
Final message: commit range, model numbers before and after, what is untested, least sure about. Agent 2 will
review afterwards (this changes input semantics: it replaces the user's value), so list every code path where the
returned value differs from the user's.

HARD CONSTRAINTS again: offline only, no OS input, off by default, no install, no SDK push.
