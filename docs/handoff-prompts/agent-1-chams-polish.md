# Agent 1: chams, clean up the split edge and make the split the real chams

## Role

You are the implementer for Hitman Hacks, a single-player, offline-only mod for HITMAN World of Assassination, built as
an internal DLL on ZHMModSDK. The user doesn't write C++; they test in the game. The split colour works and the user
likes how fast it is. Get rid of the static at the split edge, and turn the test into the normal chams.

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
Work in your own worktree: `gwt new polish`, and `gwt land polish` when done, then build once more from the main folder.
Don't edit `PROJECT.md`: put the entry you would have added at the end of your report.

## Read first

- `docs/specs/chams.md`, `docs/reviews/chams-split-impl.md` (how the split is drawn), `docs/reviews/chams-split.md`
  (Agent 2's findings).
- `docs/logs/2026-12-28-split2-ZHMModLoader.log`.
- `Mods/GlowProbe`, `tools/glow`.

## What the game showed (installed build `c253da32`, test 2 of 5, SPLIT)

It works: red on the covered part, green on the rest, on one body, with no delay, red through walls without Instinct.

- **Static at the edges.** The user circled the places where green meets red along the top of a planter, and along the
  side edge of a planter next to an NPC's legs. There it looks "static-y", as if the edge glitches. Hard to notice, and
  they want it gone. A screenshot is at `C:\Users\superCookie\Downloads\distort.png` (red hand-drawn circles).
- The same stills show small red specks inside a visible, green chest.

## Part A: the static

Find the cause before changing anything. These are guesses, none checked:

- The camera is jittered for anti-aliasing or upscaling, so the depth at an edge changes every frame and the hard green
  and red swap along it.
- The depth buffer has a lower resolution than the picture the glow is drawn on.
- The second mark pulls the body towards the camera by 1% of the distance, at most 20 cm, and the body's own parts or a
  near surface fight with that (likely for the specks).

Fix what you can prove. The mask shader is the game's, so a soft edge may not be reachable. If the static can't be
removed cleanly, say so plainly with what remains. Don't hide it by bringing back a delay or the ray rule: instant
reaction is what the user likes. If the answer depends on a graphics setting (anti-aliasing, DLSS, FSR), give the user
a test of under 2 minutes that tells which.

## Part B: the split is the chams

- **F2 / Num +** switches the split chams on and off. Off at every start. The old one-colour ray chams and the five
  tests go, with their keys and the code nothing else needs.
- No labels over NPCs in normal use. Keep what's needed to debug in the log.
- Every living NPC within 100 m, including new ones. In the last run about 75 to 90 wanted a glow and 40 got one.
  Raise that as far as is safe, nearest first, and say the number and why. Your notes say extra drawings each have
  their own 63 marks.
- Cost: each shape adds three draws (Agent 2's M1). Say what you did about it, and have the user check for stutter in a
  crowd.
- Fix Agent 2's L1 to L5. L4 and L5 are in the hook and the second drawing, so check them against your new code.
- Keep the safety: build, vtable and slot checks, refusal of a foreign override, no raw pointers across frames, restore
  on off, death, level change, restart, load and unload. No heap allocation in per-frame code.
- Menu colour pickers and the move into AimAssist come later. Don't do them.

## Done

- `build-aim.bat` says BUILD OK, `tools\lab\run.bat` passes. A green lab does not show what the game draws; say so.
- A test of under 5 minutes: the planter edge standing still and moving, a fence or glass, a crowd for stutter, restart.
- Install and rollback steps with SHA-256 for Agent 0 (don't run them). Copy the DLL to
  `projects\hitman-aim\glow-builds\`. Rollback goes to `c253da32`.
- Say whether Agent 2 should review before install, and why.

## Stop and ask

An address or signature you can't confirm, a write you can't undo, or a need to change the scope.

## Report

`docs/reviews/chams-polish-impl.md`: plain-English summary first, then test, install and rollback, what is untested, and
a self-check: null checks, loop bounds, pointers across frames, per-frame allocation, every write to the game, files
touched, diff range. Small commits, plain messages, **no AI attribution, session links or trailers of any kind**,
signing on, pushed, clean tree. Finish with a few lines the user can read on a phone.
