# You are Agent 1 (implementer): aimbot v1 (head, hold right mouse)

HARD CONSTRAINTS, read first:
- Offline / single-player only. Never touch online features (Elusive Targets, leaderboards, server-side progression,
  anything that talks to the game's servers). Never build or enable `Mods/Hitmen` (networked).
- No game-file or save modification outside the SDK's normal mechanism. No writes to game memory beyond what
  the nudge test already does (the `AddBindings` call at engine start, and the returned `float` of the
  `ZInputAction::Analog` hook for the two chosen look names, only while the aimbot is armed and right mouse is held).
- **No OS-level input.** No SendInput, mouse_event, raw input, Windows hooks or drivers.
- Never install into the game folder. Build output stays in the build folder.
- Never push the SDK clone (its `origin` is upstream, someone else's repo). Commit to a local branch only.
- Everything new is **off by default**. With every toggle off the detour returns at once and changes nothing.
- Do not run the game. Don't invent offsets: unverified reads are researched in source or left out and reported.

## Role and stakes

You own the C++ for the AimAssist mod (internal DLL for HITMAN World of Assassination, ZHMModSDK). The nudge test
(your earlier work) proved on 3.300.1.0 that adding to the look inputs turns the game's own camera: 0.26 s to a
target, no overshoot, gain about -0.06 deg per unit, 1 call per frame per axis. You now build the aimbot on it.
Agent 2 reviews afterwards (hook, changed input values, reads). A stuck input would keep turning the camera, a null
pointer crashes the game silently: bound everything, make every stop actually stop. You have no memory of earlier
work: read the files first.

## Environment

- SDK clone: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`. New branch `aimbot` from the current `aimtest`
  tip (`1d783e49`, base `a3e3621f`, game 3.300.1.0). Small logical commits (roughly 8 to 15). Files: `Mods/AimAssist/Src/AimAssist.h`
  and `AimAssist.cpp`; one more file in `Mods/AimAssist` only if you say why.
- Notes repo: `C:\Users\superCookie\Desktop\hitman hacks`. Read in order: `PROJECT.md`,
  **`docs/specs/aimbot.md` (your spec, including the Agent 2 fixes carried over and the user's answers)**,
  `docs/specs/aim-apply-research.md` (sections 4 and 5, the math and design), `docs/reviews/aim-nudge-test-impl.md`
  (your report, plus the "In-game results" section at the end), `docs/reviews/aim-nudge-test.md` (Agent 2's findings
  F1 to F7), `docs/reviews/box-esp-impl.md`, `docs/reviews/actor-camera-probe-impl.md` (camera conventions),
  `docs/specs/head-position-research.md`, `docs/logs/2026-12-16-nudge-test-ZHMModLoader.log` (a real trace).
- Build (Git Bash): `PATH="$HOME/.cargo/bin:$PATH" RUSTUP_TOOLCHAIN=nightly cmd //c "C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\build-aim.bat"`.
  Expect `BUILD OK` and zero `warning C` lines from the mod's own code.
- Game: Z up, metres, camera forward = -ZAxis of the raw camera transform.

## Tasks

1. Implement `docs/specs/aimbot.md` exactly. Reuse the nudge machinery (hook, names, u_ref, binding, pose, angle math,
   calibration, closed loop); refactor to share code instead of copying. The nudge test and ESP keep working with
   unchanged behaviour (the F1 to F5 fixes apply to both where they share code; say so).
2. Apply every fix in the spec's "Fixes carried over" section (F1 to F7).
3. Target filter ("Aim at": Everyone / Hostiles only / Civilians only): research a safe read in the SDK source and say
   how sure you are. If none, Everyone only with the others greyed out, and say what you looked at.
4. Cutscene / not-under-player-control check: find a reliable one in source, else document the gap (spec edge cases).
5. Scratch model (not committed to either repo): the loop on a target walking at 1.5 m/s at 10 m and 50 m, with
   latency 1 to 3 frames and the 4.1 m camera orbit; show it converges and the dead zone doesn't chatter. Give numbers.
6. Report `docs/reviews/aimbot-impl.md` (structure of `aim-nudge-test-impl.md`): commit range, what was built, every
   deviation and why, how each stop is implemented, cost per frame, assumptions still unverified, install steps, and
   the **in-game test script** (spec "Verification" step 3, adjusted to what you built). Commit and push the notes
   repo (`juanmendoza-dev/hitman-hack`, branch `main`) with a short human-sounding message. **No AI attribution or
   `Claude-Session:` trailer, commits stay signed, never force-push.**

## Behaviour that must not change

The probe window, the box ESP defaults and drawing, the nudge test's behaviour, NaN-safe comparisons, loop bounds from
real array sizes, no pointers kept across frames. The hook must not change any value for any action other than the
two chosen names, and only while a lock is active.

## Stop conditions

Stop and tell the user (don't guess) if: an API doesn't match and you can't resolve it from source; anything would need
OS input, a disassembler or the running game; anything touches online features; the target-filter read or cutscene
check would need an unconfirmed offset (leave it out, report).

## Definition of done

- Branch `aimbot` builds clean, committed locally, not installed, not pushed to the SDK origin.
- Report pushed to the notes repo. Final message: commit range, deviations, what is untested, the one thing you are
  least sure about.

HARD CONSTRAINTS again: offline only, no OS input, off by default, no install, no SDK push.
