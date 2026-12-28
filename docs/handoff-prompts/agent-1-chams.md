# Agent 1: chams, step 1

## Role

You are the implementer for Hitman Hacks, a single-player, offline-only mod for HITMAN World of Assassination, built as
an internal DLL on ZHMModSDK. The user doesn't write C++; they test in the game. Extend the glow probe so every NPC
glows by itself, green when seen and red when blocked, and so one short look in the game settles whether the glow can
draw through walls.

Ground rules, never break them:

1. Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
   anything that talks to the game's servers.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. Never install into the game folder, never launch the game.
4. Never push to the upstream ZHMModSDK remote.

This mod calls engine functions that change game state. A wrong address or a removed NPC is a crash. The user will test
it before Agent 2 reviews it, so keep every safety check the probe has. When in doubt, do nothing and say why.

This task is approved: skip brainstorming and plan approval. Ask only for an install or download, or a change of scope.

## Where the code lives

All mod code is in `C:\Users\superCookie\Desktop\hitman hacks` (`Mods/`, `sdk/`), pushed to `origin`. The SDK clone
`C:\Users\superCookie\projects\hitman-aim\ZHMModSDK` stays on branch `hitman-hack`. Build with `build-aim.bat`; output
is in the clone's `_build\x64-Release`. `PROJECT.md`, "Where the code lives", and `sdk/README.md` have the rest.
Work in your own worktree: `gwt new chams`, and `gwt land chams` when done, then build once more from the main folder.
Don't edit `PROJECT.md`: put the entry you would have added at the end of your report.

## Read first

- `docs/specs/chams.md`, `docs/research/chams.md`, `docs/reviews/glow-probe-impl.md`.
- `docs/logs/2026-12-28-glowprobe-ZHMModLoader.log`.
- `Mods/GlowProbe`, `tools/glow`.
- `Mods/Recorder` and `docs/reviews/lab-record-impl.md` ("Raycast findings"): the ray call, which has run in the game.

## What the first in-game run showed

User's words, summed up: no flicker or crash; only some NPCs glowed and it felt inconsistent; all were the same purple,
seen or not; a green outline; **the purple never showed through walls**. With Instinct held, an NPC behind a wall was
shown by Instinct but had no purple (not known whether that NPC had been marked).

What the log and code explain:

- NPCs were marked only by hand, 6 of them: 132, 203, 106, 20, 255, 188.
- Type 24 came with fade distances near 10, far 35. NPCs 132, 106 and 255 were marked at 83, 54 and 73 m.
- Only type 24 was made bright (at the end of the run). NPC 106 was left on type 23, fill alpha 0, far 35. A type 23
  fill has never been seen in the game.
- The green outline is what the bright key sets, on purpose. One type has one colour, and the probe never checks sight.

Through walls is **unresolved**. Read in the exe, not proven: the mask is drawn with depth test off (`0x1290189`), and
the pass runs only if one of two switches is on (`0x11E1A46`). Instinct does show people through walls, so compare what
differs between its types and path and ours (depth state, marks, the two switches, whether the NPC is still in the
render list when hidden). Spend a sensible effort there and report what you found. Don't promise it works.

## The task

1. One key turns chams on and off (off at every start). On: every living NPC within a distance cap gets the override,
   including ones that appear later. The 16-NPC limit goes.
2. Two glow types: seen and blocked. Default 24 (seen) and 23 (blocked); if your reading of the exe favours another
   pair, use it and say why. `chams.md` has the trade-offs: 22/23 may draw over 47, 19 recolours objects.
3. When switched on, set fill, matching outline, fade speed and distances for **both** types: green and red, range at
   least the distance cap. Put the old values back when switched off.
4. Sight: the Recorder's ray on layer 13, camera to a few joints; any joint reached means seen. Spread rays over
   frames, and stop colours flickering at a wall's edge with a short delay. Glass and bushes are untested, and some
   visible NPCs at about 45 m read blocked: note it, don't chase it.
5. Call the override only when an NPC's state changes.
6. On screen, a label over every NPC in range, drawn through walls: type, seen or blocked, and marked, refused (with
   why) or out of range. This is how a missing glow gets read: a "marked, blocked" label with no glow means the game
   isn't drawing it, anything else is our side.
7. The renderer allows 63 marks a frame and one NPC may use several (`0x1340B40`). Nearest first. Log wanted against
   applied.
8. Keep the existing safety: build, vtable and slot checks, refusal of a foreign override, no raw pointers kept across
   frames, and restore on toggle off, death, level change, restart and load. Say what happens on unload.

## Constraints

- Files: `Mods/GlowProbe`, `tools/glow`, `tools/lab` (to add the tests), your report. `AimAssist` and `Recorder` stay
  unchanged. SDK changes only if unavoidable, then regenerate `sdk/aimassist.patch` and say so.
- No menu work. No new dependencies, downloads or installs. No direct game-memory writes beyond the probe's calls.
- No heap allocation in per-frame code, one pass over the actor list.

## Done

- `build-aim.bat` says BUILD OK. `tools\lab\run.bat` passes and now includes the glow tests.
- Tests: all NPCs marked, seen/blocked switching, the mark limit, everything restored, and the recorded F6/F7 marks
  (`projects\hitman-aim\recordings`) replayed against the sight rule.
- A green lab run does not show that the game draws the glow. Say so in the report.
- An in-game test of about 4 steps, under 5 minutes, offline. The main one: an NPC behind a wall with a "marked,
  blocked" label, looked at without Instinct and then with it.
- Install and rollback steps with SHA-256 for Agent 0 (don't run them). Keep a copy of the DLL under
  `projects\hitman-aim\glow-builds\`.

## Stop and ask

An address or signature you can't confirm in the exe, a needed write you can't undo, or evidence that the glow cannot
go through walls at all (report it before building the rest, don't start route D).

## Report

`docs/reviews/chams-impl.md`: plain-English summary first, then the test, install and rollback, what is untested, and a
self-check: null checks on each pointer, loop bounds, pointers across frames, per-frame allocation, every write to the
game, files touched. Name the diff range for Agent 2. Small commits, plain messages, **no AI attribution or trailers of
any kind**, signing on, pushed, clean tree. Finish with a few lines the user can read on a phone.
