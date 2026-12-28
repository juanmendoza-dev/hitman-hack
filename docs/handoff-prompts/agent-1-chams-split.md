# Agent 1: chams, split colour by body part

## Role

You are the implementer for Hitman Hacks, a single-player, offline-only mod for HITMAN World of Assassination, built as
an internal DLL on ZHMModSDK. The user doesn't write C++; they test in the game. Chams work but are too basic. Make one
NPC's body show both colours at once: covered parts red, visible parts green, changing as fast as the picture does.

Ground rules, never break them:

1. Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
   anything that talks to the game's servers.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. Never install into the game folder, never launch the game.
4. Never push to the upstream ZHMModSDK remote.

This task is approved: skip brainstorming and plan approval. Ask only for an install or download, or a change of scope.

## Where the code lives

All mod code is in `C:\Users\superCookie\Desktop\hitman hacks` (`Mods/`, `sdk/`), pushed to `origin`. The SDK clone
`C:\Users\superCookie\projects\hitman-aim\ZHMModSDK` stays on branch `hitman-hack`. Build with `build-aim.bat`; output
is in the clone's `_build\x64-Release`. `PROJECT.md`, "Where the code lives", and `sdk/README.md` have the rest.
Work in your own worktree: `gwt new split`, and `gwt land split` when done, then build once more from the main folder.
Don't edit `PROJECT.md`: put the entry you would have added at the end of your report.

## Read first

- `docs/specs/chams.md`, `docs/research/chams.md`, `docs/reviews/chams-impl.md`.
- `docs/logs/2026-12-28-chams1-ZHMModLoader.log`.
- `Mods/GlowProbe`, `tools/glow`.

## The test of step 1 (in the game, installed build `bb45e4c6`)

- **The red glow shows through walls without Instinct.** The glow route is real. Keep it.
- Behind a fountain an NPC stayed red with part of the body showing. Cause not known: one seen joint of 7 should have
  turned them green. The fountain's collision may be bigger than what you see (a guess).
- Switching colour took 1 to 2 seconds as the user felt it. The design explains about half a second (two answers 0.2 s
  apart, a turn every 10 frames or so). The rest is not explained.
- About 100 NPCs wanted a glow and 40 got one. The user's first complaint about the probe was that not all NPCs glowed.

The user wants a split on the body, at the wall's edge, with no visible delay. Tuning the ray timing is not that. Don't
offer it as the answer.

## Stage A: read the exe, no build

Types 4, 6, 7, 19, 20, 21, 25 and 29 are drawn twice: the full shape, then only the part that isn't hidden, with a
second mark (depth state `+0x380`, `0x13411AF`). Of these, 19, 20, 21 and 29 don't need Instinct. Find out:

- How a mark becomes a colour: from mark allocation (`0x1340B40`) and the type colours (`0x13A3060`) to what the final
  shader is given.
- Does the second mark have a colour of its own, or share the type's?
- If it has its own, can the visible part be green while the rest stays red, and what write or hook does that need?

The shader is in the game's files, not in the exe. You may read a copy of the game data to inspect it, never change it.
If that needs a tool that isn't installed, say which and ask.

## Stage B: a look in the game, if A is promising or can't tell

A small build: each two-mark type that needs no Instinct, made bright with fill and outline clearly different, on an NPC
half behind a wall, one key to step. Give the user a test of under 3 minutes and **stop there**. This was never tried:
type 19 was applied in the first run but never made bright.

## Stage C: the split, only after A or B shows it works

- The ray rule no longer picks the colour. The split is the graphics card's, every frame.
- Every living NPC in range. Two marks each against 63 marks a frame (the game's own glows share them) means about 31
  NPCs or fewer. Find out whether that limit can be raised safely; if not, nearest first and say the number.
- The two-mark types are also used for objects or cameras. List what else changes colour, and put everything back when
  switched off.
- Keep step 1's safety: build, vtable and slot checks, refusal of a foreign override, no raw pointers across frames,
  restore on off, death, level change, restart and load. No heap allocation in per-frame code.
- Menu colour pickers and the move into AimAssist stay for later.

## If the glow can't split

Stop and report. Don't build a fallback. Give the user the choice in plain words, with cost and risk from your reading:

- Own body shapes over the skeleton (route D): a true split, looks like a mannequin. `docs/research/chams.md` lists its
  three depth problems.
- Drawing the real model again (route E): a true split on the real body, much more work. The spin work already found and
  ran the game's skinning code: `docs/specs/spin-part-c.md`, `docs/reviews/spin-impl.md`, `tools/spin`.

## Done (stage C)

- Half behind a low wall: covered part red, the rest green, the edge following the wall. Stepping out, no visible delay.
  Fully hidden all red, fully visible all green, without Instinct.
- The test covers glass, a bush, an NPC 45 m or more away, and the frame rate with chams on and off.
- `build-aim.bat` says BUILD OK, `tools\lab\run.bat` passes. A green lab does not show what the game draws; say so.
- Install and rollback steps with SHA-256 for Agent 0 (don't run them). Copy the DLL to
  `projects\hitman-aim\glow-builds\`.
- If you hook anything or write render data, say Agent 2 should review **before** install.

## Stop and ask

An address or signature you can't confirm, a write you can't undo, or a need to change the scope.

## Report

`docs/reviews/chams-split-impl.md`: plain-English summary first (which stage you reached and what the user does next),
then test, install and rollback, what is untested, and a self-check: null checks, loop bounds, pointers across frames,
per-frame allocation, every write to the game, files touched, diff range. Small commits, plain messages, **no AI
attribution, session links or trailers of any kind**, signing on, pushed, clean tree. Finish with a few lines the user
can read on a phone.
