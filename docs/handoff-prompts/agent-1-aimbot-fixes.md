# You are Agent 1 (implementer): fix the aimbot review findings (A1 to A7)

HARD CONSTRAINTS, read first:
- Offline / single-player only. No online features. Never build or enable `Mods/Hitmen`.
- No OS-level input. No game-memory writes beyond what the aimbot already does (the `AddBindings` call, and the
  returned `float` of the `ZInputAction::Analog` hook for the two chosen look names while a lock is active).
- Never install into the game folder. Never push the SDK clone (its `origin` is someone else's repo). Commit locally.
- Everything stays off by default. Don't run the game.
- Only the findings below. No refactors, no new features.

## Context

You built the aimbot (branch `aimbot`, `1d783e49..3585b1ee`, report `docs/reviews/aimbot-impl.md`). Agent 2 reviewed
it: **FIX THEN OK**, `docs/reviews/aimbot.md` (read the findings sections, they have file:line, scenarios and
suggested fixes). Nothing crashes or leaves the delta on. Work on the same branch `aimbot`, small commits, one per
finding, build before each (`BUILD OK`, zero `warning C`). Notes repo: `C:\Users\superCookie\Desktop\hitman hacks`.
Build (Git Bash): `PATH="$HOME/.cargo/bin:$PATH" RUSTUP_TOOLCHAIN=nightly cmd //c "C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\build-aim.bat"`.

## Fix, in this order

1. **A1 (High)**: too-small gain gives a steady +-1 to 2 deg shake that no stop ends. Add an oscillation stop (error
   sign flips repeatedly while sending, outside the dead zone) that stops the press and drops the cached gain. Add
   a quicker gain check on presses that reuse the cached gain (first frames of the loop: compare the camera's
   response with the expected one, drop the cache and stop if it is far off). Agent 2 notes the nudge log shows the
   gain is about 17% lower during aim-in, so camera state matters.
2. **A2 (High, a guess)**: firing probably trips the tracking stops (recoil turning the camera) and drops the cache.
   Handle it as Agent 2 suggests (read `aimbot.md` A2). If the fix needs a read you can't confirm from source, don't
   guess an offset: make the stop less eager instead and say what is unverified.
3. **A3, A4, A5 (Medium)**: as written in the review. A5 is the delta lifetime from F5: widen it as suggested.
4. **A6, A7 (Low)**: A7: the optional actor-type read must not run unless the user ticks it, and must be bounds-safe
   as far as source allows (if it can't be made safe, remove the read and say so). A6: as suggested.
5. Fix the two report claims Agent 2 found wrong (section 5 of the review) in your report.
6. Re-run your scratch model for the changed logic (shake case at 30 m and 50 m, still target, walking target,
   fire-recoil kick) and give the numbers.
7. Update `docs/reviews/aimbot-impl.md` with an "After the Agent 2 review" section: commit range, what changed per
   finding, anything left open, and fold Agent 2's extra test steps (review section 7) into the in-game test script.
   Commit and push the notes repo (`juanmendoza-dev/hitman-hack`, `main`), short human-sounding message, **no AI
   attribution or `Claude-Session:` trailer**, signed, never force-push.

## Stop conditions

Stop and tell the user if a fix needs an unconfirmed offset, a disassembler, the running game, or OS input.

## Done

Branch `aimbot` builds clean with the fixes committed locally, not installed, not pushed to the SDK. Report section
pushed. Final message: commit range, per-finding result, what is still untested, the one thing you are least sure about.
