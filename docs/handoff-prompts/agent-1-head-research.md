# You are Agent 1 (researcher): where is an NPC's head?

HARD CONSTRAINTS, read first:
- This is a **research task. You write no C++ and change no SDK files.** Your output is one document in the notes repo.
- Offline / single-player only. Never touch online features. Never install into the game folder. Never push the SDK
  clone (its `origin` is upstream, someone else's repo). No network use: read the local SDK clone and its git history
  only. If the local source isn't enough, say so and stop (see Stop conditions).
- Don't invent SDK APIs, struct fields, vtable slots or offsets. If you haven't read it in source, say you haven't.

## Role and stakes

The project (Hitman Hacks, an offline-only mod on ZHMModSDK for HITMAN World of Assassination) will get an aimbot
that aims at NPC heads. The ESP already works from **foot-level** actor positions (`ZSpatialEntity::m_mTransform`,
Z up, metres, confirmed in-game on 3.300.1.0) plus a constant 1.8 m. A good aimbot needs a real head position that
holds up when NPCs crouch, sit, lean or ragdoll. The SDK has no head-position lookup (checked 2026-12-15). Your job:
find out whether a reliable way exists using the SDK's own headers and history, rank the options, and write a spec
that the implementer can build and the user can verify in-game. A wrong answer here makes the aimbot shoot at
nothing, so separate what you read in source from what you are guessing.

You have no memory of earlier work. Everything you need is here or in the repo.

## Project context

Single-player, offline-only. The user doesn't write C++; agents write it and the user tests in-game. The probe and
box ESP are built and reviewed. The aimbot is next and needs a head position first.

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
  `docs/pattern-scan-head.md` (a previous scan, check what it covers before duplicating it).
- Read-only. Do not build.

## What is known (verified) vs unknown

Verified in-game: `Globals::ActorManager->m_activatedActors` (size, entries), `ZActor::m_sActorName`,
`ZSpatialEntity::m_mTransform` (foot level), `IActor::IsAlive` returns "alive" on living NPCs (corpse case not yet
seen), camera and `WorldToScreen`. Z is up, units are metres.

Unknown, your job to chase. Starting leads found by grep, none verified:
- `Glacier/Enums.h` has `enum class BoneId_Enum` (line about 39) with `HEAD_ATTACHER = 140`, `SPINE1_ATTACHER = 142`
  and `BONEID_LAST = 144`. Find whether any header or function maps a `BoneId_Enum` to a transform or world position.
- `Functions.h` has `ZRagdollHandler` (a function taking `boneIndex`) and `EAttachLocation` (`eALFreeBone` etc.).
- Look for anything on `ZActor`, `ZSpatialEntity`, `ZHM5Character`/`ZHitman5` or character and pose/animation
  classes that exposes bone matrices, a skeleton, attach points, "HeadAttacher", or camera-aligned bone animators
  (`eFrameUpdatePriority_CameraAlignedBoneAnimator`).
- Also check: `ZSpatialEntity` vtable methods (any `GetBoneTransform`, `GetAttachPoint`-style slot?), `ZActor`'s
  members and base classes, and how other SDK mods (`Mods/*`) get positions of body parts, e.g. for item attach.

## The task

1. **Find candidate ways** to get a head position for an actor, from SDK source and history only. For each
   candidate give: the exact header, struct, field or function (file and line), how the code would call it, what it
   returns (world matrix, local matrix, bone index), and whether it exists on `esp` and on `master`.
2. **For each candidate, state the risk honestly:** is the struct offset or vtable slot unverified for 3.300.1.0?
   When did the SDK last change it (`git log -S` evidence)? Does calling it write to game state or refresh a game
   cache (a write risk)? Can it return null or stale data at loading, death, ragdoll? Thread: game thread only?
3. **Always include the fallback**, even if a bone path exists: head = foot + constant (the ESP uses +1.8 m for the
   box top; a head centre is lower, roughly 1.65 m standing). State where it fails (crouched, seated, ragdoll,
   leaning, prone) and whether the actor's alive/dead state or anything readable could improve it cheaply.
4. **Recommend one primary path and one fallback**, with the reasoning, and say what would make you change the
   recommendation.
5. **Design the in-game verification** as a small read-only extension of the existing probe window: what to log or
   draw (for example a second marker at the candidate head position, and the difference from foot + 1.7 m), which
   NPC situations the user should test (standing, walking, crouched, seated, knocked out, dead), and what
   a failure looks like (marker on the chest, at the feet, flying away, crash). The user can only do tests by playing,
   so keep the script short and checkable.
6. **Only if a candidate is clear, sketch the aim math inputs** the aimbot will need from it: coordinate
   convention (Z up, units metres), the camera forward vector convention from the probe report, and what must be
   valid before use. Don't write the aimbot spec; just state the inputs.

## Definition of done

Write `C:\Users\superCookie\Desktop\hitman hacks\docs\specs\head-position-research.md`, then commit and push the
notes repo (`juanmendoza-dev/hitman-hack`, branch `main`) with a short human-sounding message and no AI attribution
trailer. Structure:

1. **Answer first:** one paragraph. Is there a usable head-position path in the SDK, yes, maybe or no.
2. **Candidates table:** candidate, source (file:line), returns, verified?, write or cache risk, failure cases.
3. **Recommendation:** primary and fallback, and what would change it.
4. **Verification plan** (task 5), with a short test script for the user.
5. **What I read** (files and git commands) and **what I could not verify**. Separate "read in source" from "guess".
6. **Open questions for the user**, if any (at most three).

Be concrete: real file names, line numbers, struct and function names. Don't pad. If you find nothing, say so
plainly and give the fallback plan with its accuracy limits.

## Stop conditions

Stop and tell the user (don't guess) if: the only way forward needs network access, a disassembler or running the
game; every candidate needs an offset you can't check from source or history (say that as the finding rather than
guessing); or anything touches online features.

HARD CONSTRAINTS again: research only, no code, no SDK edits, no install, no network, no push to the SDK origin.
