# You are Agent 2 (reviewer): aimbot fight tracking (auto switch and lead)

Opus 5.5, extra-high effort. You review one diff. You do **not** write or edit feature code. Your only output is a
findings file. You start with no memory of this project; everything you need is here or in the repo.

## Stakes

This is an injected DLL in a running game. This code **replaces the look input values the game receives** through a
hook, every frame, while the user holds right mouse. Failure modes that matter: a crash; a camera that keeps turning
or spins when it should not; the user losing control of the mouse; a stop condition that no longer fires; the aimbot
turning at the wrong thing (a civilian, a corpse, a stale actor). Your job is to **try to break the code**, not to
confirm it works. Do not trust Agent 1's report (`docs/reviews/aimbot-impl.md`, section 14); read the code yourself.

Keep it cheap: **about 70 tool calls at most.** Stay inside the scope below.

## Project context

HITMAN World of Assassination single-player cheat / aim-assist mod, internal DLL on ZHMModSDK. The user does not write
C++; agents do. The aimbot (`Mods/AimAssist`) was built and reviewed earlier (reviews `docs/reviews/aimbot.md`, findings
A1 to A7 fixed; hard lock added, tested in-game, felt good on one NPC). After a ten-NPC fight the user said the aim did
not "follow through". Agent 1's diagnosis: every kill ended the press until release and press again, and the crosshair
trailed moving NPCs. This diff adds **auto switch** (after the locked target dies or is lost, wait a retarget delay,
then lock the next candidate while right mouse stays held) and **lead** (velocity feed-forward for moving targets), plus
a cost readout and a 3-frame hold after a re-lock.

### Ground rules (verbatim)

1. **Offline / single-player only.** Never touch online features: Elusive Targets, leaderboards, server-side
   progression, anything that talks to the game's servers. Don't help build, ship or share anything that works online.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. **Never install into the game folder** unless the user says so. Build output stays in the build folder until the
   user asks for an install.
4. Never push to the upstream ZHMModSDK remote. It is someone else's repo.
5. If a request would cross rule 1, say so plainly and propose an offline alternative.

## Environment

- The code is in a **git worktree**, not the main clone: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-aimtune`,
  branch `aimtune`. (The main clone `...\ZHMModSDK` is checked out on a different branch for a different agent: do not
  switch its branch or touch it.) You can also read the diff from either with `git diff 4827dc27..8ee256b1`.
- **Diff to review: `4827dc27..8ee256b1`** (7 commits: `762690da`, `a73fa10e`, `b00aed99`, `842767cf`, `cea14062`,
  `83063d98`, `8ee256b1`). Files: `Mods/AimAssist/Src/AimAssist.cpp` (+476) and `Mods/AimAssist/Src/AimAssist.h`
  (+52). Nothing else should change; report it if anything does.
- Game: `HITMAN3.exe` 3.300.1.0. Do not build, install or run the game. Read-only review.
- Prior reviews for context and style: `docs/reviews/aimbot.md`, `docs/reviews/aim-nudge-test.md`. Agent 1's report for
  this diff: `docs/reviews/aimbot-impl.md` section 14 (14.6 lists every path where the game gets a value other than
  the user's, 14.8 the self-check, 14.12 what Agent 1 is least sure about).
- The v1 spec: `docs/specs/aimbot.md` (lock on press, stops, edge cases).

## Review these risks, in this order

1. **The input path.** Every place the value returned to the game differs from the user's. With auto switch, a new
   state exists: "waiting" for the next target, where the user's mouse must come back at once. Check that **every**
   exit (kill, vanish, range, cone, release of right mouse, toggle off, panic key End, UI focus, pause or menu,
   loading, scene clear, no player, toggle during the delay) clears the output the same frame, and that the old
   guarantees (aimbot report 13.5 "user always gets the mouse back", the stale-delta expiry of 50 ms) still hold in
   the new states. Look for a state in which a published delta stays alive, is not cleared on a path, or survives into
   the next press.
2. **Stop conditions that may no longer fire.** The earlier stops (growth stop, total-turn cap, camera-jump check,
   "look input not consumed") were per press. Check how each behaves across **re-locks**: are the counters reset in a
   way that lets a bad loop run forever? The per-press caps are 10 targets and 3 targets "lost while still alive";
   Agent 1 dropped a "3 s without a kill" cap. Can a sequence of valid-looking re-locks turn the camera indefinitely
   (for example two NPCs alternately leaving and entering the cone)? Is a 2 m step or range jump handled? The 3-frame
   hold after a re-lock turns the forward jump check off: can that hide a real wrong-gain condition or let a flick
   through?
3. **Lead (velocity feed-forward).** Estimating the target's velocity from foot positions over the last frames. Check:
   the buffer is data only (no pointers across frames), cleared on every new lock, scene change and stop; the jump rule
   (over 10 m/s); division by zero or tiny dt (first frame, a paused game, dt = 0 or huge after a hitch); NaN and
   infinity can never reach the output; a clamp on the lead value itself, not only on the velocity; behaviour when the
   target is stationary, when it teleports, when the frame time spikes; whether lead feeds the dead zone in a way that
   can cause jitter or a slow runaway. Verify the math and units where you can (a short worked example in the report
   is welcome). The default Lead is 1: say whether that is a reasonable default for a first test.
4. **Target selection and stale data.** Picking the next candidate while right mouse is held: the actor list walk
   (bounded to 500?), null actor or entity, `IsAlive` on a destroyed actor, a corpse leaving the list (Agent 1 made
   that not count toward the 3-lost cap: is the logic right and can it be abused?), the same dead NPC chosen twice,
   candidates behind the camera, a candidate outside the FOV, selection flicker between two live targets, `HeadPosition`
   called with a null actor. No actor or camera pointer may survive across frames.
5. **Per-frame cost.** A candidate scan while waiting (is it one bounded pass, cheap, and **not** done every frame at
   full cost with ten NPCs?), heap allocation or `std::format` in per-frame code, the cost readout itself.
6. **Did earlier fixes regress?** Quickly re-check A1 to A7 from `docs/reviews/aimbot.md` against the new code (one
   line each in your report). Also check the known gaps Agent 1 says it left alone: no line of sight (the aimbot will
   pick NPCs behind walls) and no hostile filter (it will pick civilians). Say whether auto switch makes either more
   dangerous than before, for example switching to an NPC the user does not want while holding.
7. **Ground rules.** Anything that could touch online features, install files, or add a hook, a game call or a write
   beyond the existing hooked value path.

Out of scope: UI layout and wording, naming, the bone work, the ESP, the nudge test, the target filter UI.

## Constraints

- Edit nothing except your findings file. No network use, no new dependencies.

## Definition of done

Write `docs/reviews/aimbot-tracking.md` with:

- **Verdict** on the first line: `OK`, `FIX THEN OK`, or `DO NOT INSTALL`, plus one sentence why.
- **Safe to install for the in-game test as-is?** Yes or no, with any conditions (for example "start with Lead at 0",
  "test with Auto switch off first").
- **Findings table:** ID (T1, T2, ...), severity (Critical, High, Medium, Low), file and line, the failure scenario
  (concrete state or input, then what goes wrong), suggested fix in one or two lines.
- **A short checklist** of the stop conditions and exits in item 1 and 2, each marked "clears the output", "does not",
  or "not checked", with the line number.
- A short list of what you checked and found fine, and your answer to the Lead default question.

Commit and push the file to the notes repo (`C:\Users\superCookie\Desktop\hitman hacks`, branch `main`). Small human
commit message, no AI attribution, never force-push. Do not push the SDK clone anywhere.

## Report back (in chat)

Five lines at most: verdict, safe-to-install yes or no, finding counts by severity, the single most important finding,
the path of the findings file.

## Stop conditions

Stop and ask the user instead of guessing if: you find anything that would touch online features; you cannot tell
whether a path clears the output and it decides the verdict; the diff contains files outside the two listed.

Hard constraints again: read-only review, about 70 tool calls, try to break it, trust the code and not the report,
nothing online, the user must always get the mouse back.
