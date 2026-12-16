# Spec: aimbot v1 (head, hold right mouse)

Status: DRAFT 2026-12-16, written by Agent 0. Needs the user's OK on the "Questions" at the end. Offline, single-player only.

## What it does

While the toggle is on and the user holds right mouse (the game's aim key), it picks the living NPC nearest to the
crosshair inside an FOV cone and a range cap, and turns the camera so the crosshair sits on that NPC's head. It turns
the game's own camera by adding to the game's look inputs. Method proven in-game on 3.300.1.0 (nudge test,
`docs/reviews/aim-nudge-test-impl.md`, results section): the camera turned to the target in 0.26 s, no overshoot, no
mouse input from the user. No mouse injection, no game-memory writes, no OS input.

## Decisions already made by the user

- Head only. Trigger: toggle on + hold right mouse. Internal method (look inputs), not mouse injection.
- Target: nearest to the crosshair inside an FOV cone, with a range cap, alive only.
- Head = foot + 1.65 m, behind ONE swappable function.
- Strength slider. Off by default. Panic key. Do nothing in menus, cutscenes or with no player.
- No line-of-sight check in v1 (it will aim at NPCs behind walls if they are in the cone and range).
- Agent 2 review required.

## Reuse (do not rewrite)

- Look-input hook, picked names (`eIAKBMLookHorizontal` / `eIAKBMLookVertical`), u_ref measurement, published delta
  with the 50 ms expiry, the `mb2` aim-key binding, camera pose read, angle math, gain calibration, closed loop.
  All in `AimAssist` on branch `aimtest`. New branch `aimbot` off `aimtest`.
- Actor collection from the ESP (alive actors in range, up to 500, bounded loops). It must run when the aimbot is on
  even if the ESP is off.
- Keep the nudge test and ESP working. Share code, do not copy it.

## Target selection

- Head point H = HeadPosition(actor). One function, v1 body: foot position + (0, 0, head_height). Default
  head_height 1.65 m, with a slider 1.2 to 1.9 so the user can tune it in-game. Comment: standing, seated, crouched
  and ragdolled NPCs are not handled.
- Angle to H = angle between the camera forward and (H - C), computed with atan2(|a x b|, a . b) as in the nudge test.
- Candidate if: alive, finite position, distance 1.5 m to range cap (slider 10 to 200 m, default 50), angle to H inside
  the FOV cone (slider half-angle 2 to 60 deg, default 15). The player is never a candidate.
- Pick the smallest angle. Ties: nearer one.
- **Lock on press.** The target is chosen once, when right mouse goes down, once the aim-in camera has settled (same
  settle check as the nudge test). It stays locked while right mouse is held. No re-targeting while held. If the
  locked target dies, vanishes, leaves range or goes outside twice the FOV cone: stop for this press (no new target
  until the user lets go and presses again). A new press picks again.
- No candidate at the press: do nothing that press, status says "no target".
- Skip dead NPCs. Knocked-out NPCs: skipped only if the knocked-out check proves reliable, else they are valid targets
  (gap, record it).

## Turning

- Nudge-test closed loop, but tracking: the target moves, so the loop runs for as long as right mouse is held. No
  "done" stop. Each frame recompute the error from the current camera position and the current H.
- u = clamp(k * e / g, -u_ref, +u_ref) per axis, k from the strength slider (0.05 to 1.0, default 0.3; the nudge
  test used 0.3 and converged with no overshoot). Higher k is snappier and risks overshoot, so the slider's top end
  is 0.6 unless Agent 1 shows k up to 1 is safe.
- Gain g: measure it with the existing calibration pulses on the first press after the scene loads, then reuse it
  for later presses. Re-measure if the closed loop trips its growth stop, or on a new scene. Reason: the pulses turn
  the camera about 6 deg visibly and cost 0.25 s per press. Risk: sensitivity or camera-mode change makes the cached gain
  stale. The growth stop catches it. Agent 1 may instead calibrate every press if caching is not safe. Say which in the report.
- Dead zone: stop adding input when both errors are under 0.2 deg (so it doesn't jitter on the head), start again if
  the error exceeds 0.4 deg.
- Safety stops, by itself: error grows 6 frames in a row, total turn in one press over FOV + 20 deg, a calibration pulse
  moves the camera under 0.05 deg ("look input not consumed").
- Stops at once: right mouse released, toggle off, panic key, SDK UI focused, pause/menu/loading (delta expires within
  50 ms), scene clear, no player, no usable camera.

## Controls (one ImGui window "AIMBOT", ESP window untouched)

- Toggle (default off, not saved as on). FOV half-angle, range, strength, head height sliders.
- Panic key: default End, through the same SDK binding system as the aim key (tap). Pressing it switches the toggle
  off and stops any turn. The window shows the key.
- Live status: aim key held yes/no, state (idle / settling / calibrating / tracking / stopped: reason), locked target
  distance, angle to head, error yaw/pitch.
- Marker on the locked target's head point (cyan "x" via `DrawText2D`, as the nudge test does).
- "Dump aimbot result to log": last press (target distance, angles, frames, final error, gain used, stop reason).

## Edge cases (none may crash)

| Situation | Behaviour |
|---|---|
| Menu, loading, paused, SDK UI focused | Nothing turns. Delta expires. |
| No player / no camera / unusable camera (roll, pitch over 80) | Nothing turns, status says why. |
| Cutscene or camera not under player control | Agent 1 looks for a reliable check (e.g. current camera is not the player's camera) and reports. If none: the growth stop and "look input not consumed" are the backstop, listed as a gap. |
| Actor array null or size out of range | No candidates. Bounded loops (max 500). |
| Actor null, non-finite position | Skip. |
| Look names not seen or u_ref 0 | "can't start: ..." as the nudge test does. |
| Two presses fast | One lock per press. |
| Scene unload while locked | Stop. Keep no game pointers across frames. |
| User moves the mouse while it runs | Their input adds to ours. Fine, it is the same value path. Dump shows user input. |

## Out of scope for v1

Line of sight, bone-accurate head, auto-fire, prediction for moving targets (known gap: fast NPCs lag), controller
support, saving settings, target switching while held, ignoring civilians or guards.

## Verification

1. Agent 1: builds, scratch model of the loop with a moving target (walking speed 1.5 m/s at 10 and 50 m) shows it
   converges and the dead zone doesn't chatter. States the numbers.
2. Agent 2 review (hook, input changes, reads).
3. User in-game, offline, Paris, practice on non-hostile NPCs:
   - Toggle off: right mouse behaves exactly as normal. Toggle on, no NPC in cone: nothing turns, "no target".
   - NPC in cone, hold right mouse: view turns to the head and stays on it, a shot goes where the "x" is.
   - Two NPCs: the one nearer the crosshair is picked. Let go, press again: picks again.
   - Walking NPC: stays on it. Kill the locked NPC mid-hold: it stops, doesn't jump to another.
   - End key stops it. Esc mid-turn: nothing turns in the pause menu. Cutscene/loading: nothing turns.
   - Seated and crouching NPC: note where the "x" sits (head height is off for them, accepted).
   - Change head height slider: "x" moves.
4. Report what the "x" does on a seated NPC and a dead NPC (answers the corpse `IsAlive` and head-height questions).

## Questions for the user

1. Defaults: FOV 15 deg half-angle, range 50 m, strength 0.3, panic key End. OK?
2. Gain cached across presses (fewer visible jerks) or measured every press (already proven)? Recommended: cached.
3. Lock on press (recommended) or re-pick the nearest every frame while held?
4. Target civilians and guards alike (default), or add an "ignore civilians" tickbox?
