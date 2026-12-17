# Agent 1: aimbot tracking in a fight (auto-switch after a kill, follow moving targets)

Paste this whole file as the first message of a fresh session. You have no memory of this project; this file and the
files it names are everything you know.

## 1. Role and stakes

You are Agent 1, the **implementer**, on "Hitman Hacks". You improve the existing aimbot (`Mods/AimAssist`) after the
user's in-game test in a fight with about ten NPCs. The user said, in their words:

- "The smoothing is horrible. It does not follow through. In a fight with ten of them you'd expect it to lock onto the
  head and kill all ten, and it's horrible."
- "It's kind of good, but it's still not locking onto the head. The NPCs move their head a bit forward sometimes, that
  is part of the animation." (This one is the **bone work**, a separate track: another agent is fixing the head
  position probe. Do **not** attempt a bone-accurate head. `HeadPosition` stays one swappable function.)
- Earlier (same day) they said the smoothing itself was fine and the lock felt "pretty good". So the new complaint is
  probably about **what the aimbot does around kills and moving targets**, not the turn speed. I have not confirmed
  that with the user. **Find out from the code, with numbers, before you change anything** (section 6.1).

Reminder of how the v1 spec behaves (`docs/specs/aimbot.md`): the target is chosen **once, on the right-mouse press**,
and stays locked while held. **If the locked target dies, vanishes, leaves range or leaves twice the FOV cone, the
aimbot stops for the rest of that press**, and picks again only after the user lets go and presses again. Target
switching while held and prediction for moving targets were explicitly "out of scope for v1, known gap". That very
likely explains "doesn't follow through" in a ten-NPC fight. It is a hypothesis until you confirm it in the code.

The user's in-game test is the final check. Keep the risk of a crash or a stuck view at zero: this code writes input
values through a hook into the game. An agent will review your diff afterwards and try to break it.

## 2. Project context and ground rules (verbatim)

Project: a single-player, offline-only aimbot and box ESP for HITMAN World of Assassination, an internal DLL mod on the
open-source ZHMModSDK (C++ mod loader, upstream `OrfeasZ/ZHMModSDK`). The user does not write C++; agents write and
review the code and the user tests in-game. Agent 0 plans, Agent 1 (you) implements, Agent 2 reviews.

1. **Offline / single-player only.** Never touch online features: Elusive Targets, leaderboards, server-side
   progression, anything that talks to the game's servers. Don't help build, ship or share anything that works online.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. **Never install into the game folder** unless the user says so. Build output stays in the build folder until the
   user asks for an install.
4. Never push to the upstream ZHMModSDK remote. It is someone else's repo. Commits in the SDK clone stay local.
5. If a request would cross rule 1, say so plainly and stop.

Extra rules:

- No mouse injection, no OS input, no `SendInput`. No new hooks beyond the look-input detour that already exists. No
  writes to game memory beyond what the existing hooked value path already does. List every path where the game gets a
  value other than the user's.
- No new dependencies. Keep the diff inside `Mods/AimAssist/` (plus notes).
- **Do not use the `gwt` helper**, and never run `git push` inside the SDK clone: its `origin` is the upstream repo.

## 3. Environment

- The main SDK clone `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK` is **in use by another Agent 1** (a probe
  fix, branch `bonememprobe3`). Do not switch its branch and do not build in it. Work in your own git worktree:

  ```
  git -C C:\Users\superCookie\projects\hitman-aim\ZHMModSDK worktree add -b aimtune C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-aimtune aimbot
  ```

  Branch `aimtune` is off `aimbot` (head `4827dc27`, the hard lock build the user has installed). Small logical commits,
  local only.
- Build in the worktree: `build-aim.bat` uses its own folder, so run it from there:
  `PATH="$HOME/.cargo/bin:$PATH" RUSTUP_TOOLCHAIN=nightly cmd //c "C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-aimtune\build-aim.bat"`.
  **The first build in a new worktree is a full build** (the main clone's `_build` is about 5 GB). The vcpkg binary
  cache may make it faster, but that is unverified. Check free space on C: first; if it is under 15 GB, stop and tell
  the user. Without `RUSTUP_TOOLCHAIN=nightly` the SDK's Rust step fails (unrelated to your code).
  DLL: `_build\x64-Release\Mods\AimAssist\AimAssist.dll` in the worktree. Do not copy it anywhere.
- Source: `Mods/AimAssist/Src/AimAssist.cpp` (about 4,100 lines) and `AimAssist.h` (about 700). Read the aimbot parts
  fully before changing anything.
- Game: `HITMAN3.exe` 3.300.1.0. Notes repo (reports): `C:\Users\superCookie\Desktop\hitman hacks`, branch `main`.
  Commit and push there freely: small human commit messages, no AI attribution, never force-push.
- Do not run the game. The user tests it.
- Python is available for a scratch model (see `hl_model.py` mentioned in the aimbot report, section 13.3).

## 4. Read these first

1. `docs/specs/aimbot.md`: the v1 spec: lock on press, stops, edge cases, out of scope.
2. `docs/reviews/aimbot-impl.md`: Agent 1's reports. Most useful: sections 2 (design), 3 (conventions and scratch
   model), 5 (how each stop is implemented), 7 (cost per frame), 13 (hard lock and faster lock-on, 13.5 "the user
   always gets the mouse back", 13.6 every path where the returned value differs from the user's, 13.10 test script).
3. `docs/reviews/aimbot.md`: Agent 2's findings A1 to A7 on the aimbot and what was fixed. Do not regress them.
4. `docs/reviews/aim-nudge-test.md` only if you need the original closed-loop background.

## 5. Verified facts versus assumptions

**Seen in-game (user, 2026-12-17, offline):**

- Hard lock build (`4827dc27`) feels good on a single NPC; the mouse no longer pulls the view off.
- Head height is foot + 1.65 m (slider 1.2 to 1.9). Seated NPCs are missed; the user said it was not serious.
- In a ten-NPC fight, the user judged the smoothing and "follow through" horrible. No log or dump was taken. I don't
  know whether the aimbot stopped after the first kill, lagged on moving targets, picked the wrong NPC, or something
  else.
- The user also tested the bone probe v2 the same session, which made the game lag badly while its window was open.
  The aimbot was tried with the probe window closed, but **I don't know that the lag was gone**. Measure your own
  per-frame cost (section 6.4) so we can rule the aimbot in or out.

**Not verified:** any behaviour of the aimbot in a crowd; the target filter (Hostiles / Civilians) still reads as
"not available" and has never been confirmed in-game; there is no line-of-sight check, so in a fight it will also pick
NPCs behind walls and civilians.

## 6. The task

### 6.1 Diagnose first (no behaviour change yet)

From the code and a scratch model, write down in the report:

1. **Exactly which conditions end a press** and what the state shows after each (kill, vanish, out of range, outside 2x
   FOV, total-turn cap, growth stop, user mouse, UI focus, and so on). Say whether killing the locked NPC ends the lock
   until the user releases and presses again.
2. **What happens to a target moving at walking and running speed** (1.5 and 4 m/s, crossing and approaching, at 10
   and 30 m): the steady-state angle error of the current law and the time to get within 1 degree. Use your existing
   scratch model; update it to the hard-lock build. The error with no prediction at a constant angular velocity is
   a known tracking lag: state the number.
3. **A ten-NPC scenario** (a scratch simulation is enough): ten targets at 8 to 25 m spread around the crosshair, the
   user holding right mouse, each dying about 0.4 s after a lock. How long does the current build take to kill all of
   them, counting the release and press the user needs? Compare with the new build you produce.
4. Say plainly whether your findings support the hypothesis in section 1. If the numbers say the cause is something
   else, say so and fix that instead (stop and tell me if it changes the scope).

### 6.2 Auto-switch while right mouse is held

When the locked target dies, vanishes, leaves the range cap or leaves 2x the FOV cone, **do not end the press**.
Instead pick the next candidate by the same rule as a normal press (alive, in range, inside the FOV cone, smallest
angle to the head, ties nearer), after a short **retarget delay** (slider, 0 to 0.5 s, default 0.15 s, so the kill is
visible and the view doesn't snap in the same frame). Details:

- A tickbox **"Auto switch target"** (default **on**, not saved as on across sessions, like the other toggles).
- The current rule "no new target until the user lets go and presses again" stays when the tickbox is off.
- The new lock goes through the same aim-in, soft-start and safety stops as a fresh press, with per-target counters
  reset (the growth stop, the per-target total-turn cap). **Also keep a cap per press** (suggest 6 targets or 3 s
  without a kill, your call, say what you chose) so a bug can never keep turning the camera indefinitely.
- If no candidate exists, go idle in the "waiting" state: nothing is sent, the user's own mouse input returns at once
  (section 13.5 of the aimbot report: the user always gets the mouse back), and the aimbot keeps looking for a
  candidate each frame while the button is held. Make sure this idle search is the cheap bounded one-pass kind.
- Do not pick the same corpse again: `IsAlive` is the check; dead NPCs are never candidates. Do not switch to a
  different living NPC while the current one is still valid (no flicker between two targets): keep the existing "lock
  on press" behaviour for a live target.
- The status line and the dump show: switches this press, the reason for each switch, time between kill and the next
  lock.

### 6.3 Following a moving target

Add a bounded **lead** (feed-forward) so the crosshair doesn't trail a walking NPC:

- Estimate the head point's velocity from the **last few frames' positions** of the locked target (read through the
  same accessors the aimbot already uses; no new game calls). Smooth it (short filter), clamp it to a sane maximum
  (for example 10 m/s) and ignore a jump (teleport, animation snap) by a rule you state.
- Add the predicted angular velocity to the closed loop so the steady-state error for a constant-velocity target
  tends to zero. A slider **"Lead"** from 0 (off) to 1 (full), default chosen by your scratch model, and say what it
  is. The existing dead zone and the overshoot behaviour must not get worse: show the model numbers.
- No pointers kept across frames: only the last few position values (data) are kept, and they are cleared on every new
  lock, scene change and stop.

### 6.4 Cost per frame

Report the per-frame cost of the aimbot with a ten-NPC crowd in the model (reads, candidate scan, number of game
calls: `IsAlive`, `QueryInterface`, transforms) before and after. Use `QueryPerformanceCounter` readouts in the AIMBOT
window if useful (cheap, no per-frame heap allocation). The candidate scan must still be one bounded pass over at most
500 actors. If it costs more than about 100 microseconds per frame with 10 NPCs in range, say why.

### 6.5 Do not change

- The hard lock, the soft start, the cached gain logic, the panic key (End), the stops for UI focus, menus, pause,
  loading, scene clear, the "mouse always returns" guarantees, the head height slider and `HeadPosition`.
- The target filter UI (still Everyone only). The fix for it is a separate task.
- Do not add line of sight in this task. Say in the report what the crowd behaviour is without it (it will pick NPCs
  behind walls and civilians), as a known limitation.

### 6.6 Edge cases (each must end in a visible state and no crash)

Locked target dies at the same frame the user releases right mouse; two targets die in one frame; the next candidate
is behind the camera or at the edge of the FOV cone; the actor array shrinks while locked; scene unload mid-switch;
user pushes the mouse during the retarget delay; ten candidates in the cone at once; no candidates for several
seconds; lead estimate fed a teleport; toggle off or panic key during the delay.

## 7. Constraints

- Files: `Mods/AimAssist/` only. The nudge test and the ESP must keep working: share code, don't copy it.
- No heap allocation in per-frame code, no pointers kept across frames, all loops bounded, null checks on every
  pointer, a finite-number check on every value that feeds the math.
- State coordinate conventions and units in a comment above any new math and name the inputs you assume valid.
- Keep the diff readable. Do not refactor code you do not need to touch.

## 8. Definition of done

1. Builds with no warnings from your code. Quote the `BUILD OK` line.
2. Update `docs/reviews/aimbot-impl.md` with a new section (**14. Fight tracking**): the diagnosis (6.1) with
   numbers, what changed and why, per-commit table, model numbers old vs new (single target, walking target, ten-NPC
   scenario), every path where the game gets a value other than the user's (13.6 updated), cost per frame, the
   updated **self-check** (null check on every pointer; loops bounded; no pointers kept across frames; no allocation
   in per-frame code; files touched within scope; no writes to game memory beyond the hooked value path, each listed;
   no new game calls, each listed), deviations, what is untested, and the one thing you are least sure about.
3. A short in-game test script for the user (offline, single-player, a Hitman 1 mission with several NPCs; **install
   is not yours to do**): single NPC regression (lock, release, mouse returns); kill the locked NPC and see whether it
   switches after the delay; a group of 3 to 5 NPCs; a walking NPC with Lead at 0 and 1; panic key mid-switch; the
   numbers from the dump the user should paste back.
4. List of what is untested.

## 9. Report back (in chat)

Eight lines at most: build result, branch and last commit, DLL path, the diagnosis in one line (was the hypothesis
right?), what you added, what you did not change or dropped and why, the one risk you are least sure about, the path
of the notes section. Then commit and push the notes.

## 10. Stop conditions

Stop and ask the user instead of guessing if: your diagnosis says the cause is not the stop-after-kill or the lack of
lead and you would need a bigger change; the change would need a new hook, a new game call or a write beyond the
existing hooked value path; free space on C: is under 15 GB; the worktree build fails for a reason unrelated to your
code; anything would touch online features.

Hard constraints again: offline only, no mouse injection or OS input, no new hooks, the user always gets the mouse
back, bounded loops and null checks, do not touch the main clone or its branch, never push the SDK clone, no install.
