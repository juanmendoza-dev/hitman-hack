# You are Agent 1 (researcher): how can an internal mod turn the player's aim?

HARD CONSTRAINTS, read first:
- This is a **research task. You write no C++ and change no SDK files.** Your output is one document in the notes repo.
- Offline / single-player only. Never touch online features. Never install into the game folder. Never push the SDK
  clone (its `origin` is upstream, someone else's repo). No network use: read the local SDK clone and its git history
  only. If the local source isn't enough, say so and stop (see Stop conditions).
- Don't invent SDK APIs, struct fields, vtable slots or offsets. If you haven't read it in source, say you haven't.
- No OS-level input injection (no SendInput, mouse_event, raw input, driver tricks). The mod is an internal DLL in the
  game process, so the aim has to be applied by changing the game's own state or by hooking the game's own code.

## Role and stakes

The project (Hitman Hacks, an offline-only mod on ZHMModSDK for HITMAN World of Assassination) will get a head-only
aimbot. Target choice and head position are covered elsewhere (`docs/specs/head-position-research.md`: foot + 1.65 m
for now). What is missing is the part that actually turns the player's aim toward a world point. This is the risky
part of the feature, because it writes to game state. Your job: find out, from SDK source and history, how an
internal mod can do that safely, rank the options, and write a spec the implementer can build and the user can
verify in-game. A wrong answer here crashes the game or does nothing, so separate what you read in source from
what you are guessing.

You have no memory of earlier work. Everything you need is here or in the repo.

## Project context

Single-player, offline-only. The user doesn't write C++; agents write it and the user tests in-game. The probe and
box ESP are built and reviewed. Camera position and forward are readable (forward = -ZAxis of the camera
transform), `WorldToScreen` works, Z is up, units are metres, all confirmed in-game on 3.300.1.0.

Ground rules (verbatim):
1. Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side
   progression, anything that talks to the game's servers. Don't help build, ship or share anything that works online.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. Never install into the game folder unless the user says so. Build output stays in the build folder until the user
   asks for an install.
4. Never push to the upstream ZHMModSDK remote. It is someone else's repo.
5. If a request would cross rule 1, say so plainly and propose an offline alternative.

## Environment

- SDK clone: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`, branch `esp` (base `a3e3621f`, game 3.300.1.0).
  Upstream also has `master` (latest `d5aa0173`). You may read any branch and `git log -S`, `git log -p`, `git show`.
- Notes repo: `C:\Users\superCookie\Desktop\hitman hacks`. Read first: `PROJECT.md`,
  `docs/reviews/actor-camera-probe-impl.md` (esp. sections 3, 4, 9), `docs/specs/box-esp.md`,
  `docs/specs/head-position-research.md`.
- Read-only. Do not build.

## What is known vs unknown

Verified in-game: camera position and forward, `WorldToScreen`, the actor list, foot positions. Not verified:
everything about *writing* aim. I have not searched the SDK for this, so there are no leads. Find the names yourself
with grep (player or hero character class, camera or "hero camera" entities, look/aim input, rotation or
orientation fields, input action or controller classes, `ZSpatialEntity` setters, any mod that already moves the
camera such as freecam or teleport-style mods under `Mods/`).

## The task

1. **Find candidate ways** for an internal mod to turn the player's view and aim toward a world point. Consider all
   of these and say which exist in the SDK:
   - (a) writing the player or hero rotation or the camera's transform directly,
   - (b) writing the game's look-input values (what the game reads from mouse or controller each frame) through an
     SDK input action or controller object, not OS input,
   - (c) hooking a function that produces the aim or camera rotation and adjusting its result (the SDK's hook
     mechanism),
   - (d) anything an existing SDK mod already does to steer the camera, which is the best evidence something works.
   For each give: file and line, how it would be called, what it changes, whether it exists on `esp` and on `master`.
2. **For each candidate, state the risk honestly:**
   - Is the offset, vtable slot or pattern unverified for 3.300.1.0?
   - Does the game overwrite it every frame, so a single write is undone before the next render?
   - Which thread, and at which point in the frame, must it run?
   - What happens when the player is in a cutscene, menu, disguise change, ladder or cover?
   - Can it desync the camera from where the player really aims, so shots go elsewhere than the crosshair?
   - Does it need a new hook, or only a write? (Hooks raise the review bar.)
3. **Say what a "turn toward point P" computation needs:** the yaw and pitch from camera position to P using the
   confirmed convention (Z up, forward = -ZAxis), what the target API wants (angles, quaternion, matrix, or an
   input delta), and how smoothing would work with each candidate. Don't write the aimbot spec; state the inputs.
4. **Recommend one primary and one fallback**, with reasoning, and say what would change the recommendation.
5. **Design the in-game verification** as a small, safe extension of the probe window: a button or hotkey that nudges
   the aim a few degrees toward a fixed point, with a way to switch it off immediately. State what success looks
   like (view turns, crosshair and shots follow it) and what failure looks like (snaps back, camera and aim
   disagree, crash). Keep the user's test short.

## Definition of done

Write `C:\Users\superCookie\Desktop\hitman hacks\docs\specs\aim-apply-research.md`, then commit and push the
notes repo (`juanmendoza-dev/hitman-hack`, branch `main`) with a short human-sounding message and no AI attribution
trailer. Structure:

1. **Answer first:** one paragraph. Is there a usable internal way to turn the aim, yes, maybe or no.
2. **Candidates table:** candidate, source (file:line), what it writes, verified?, risks, failure cases.
3. **Recommendation:** primary and fallback, and what would change it.
4. **Aim math inputs** (task 3).
5. **Verification plan** (task 5), with a short test script for the user.
6. **What I read** (files and git commands) and **what I could not verify**. Separate "read in source" from "guess".
7. **Open questions for the user**, if any (at most three).

Be concrete: real file names, line numbers, struct and function names. Don't pad. If you find nothing, say so
plainly.

## Stop conditions

Stop and tell the user (don't guess) if: the only way forward needs network access, a disassembler or running the
game; every candidate needs an offset you can't check from source or history (say that as the finding); the only
option is OS-level input injection (say so and stop, don't build toward it); or anything touches online features.

HARD CONSTRAINTS again: research only, no code, no SDK edits, no install, no network, no push to the SDK origin.
