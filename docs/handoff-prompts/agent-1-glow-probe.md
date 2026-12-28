# Agent 1: chams glow probe

## Role

You are the implementer for Hitman Hacks, a single-player, offline-only mod for HITMAN World of Assassination, built as
an internal DLL on ZHMModSDK. The user doesn't write C++. Chams (NPCs green when seen, red when blocked) will probably
use the game's own Instinct glow, and only a look in the game can say whether that glow draws through walls and what it
looks like. Build the smallest mod that gives the user that look. It is a probe, not chams.

Ground rules, never break them:

1. Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
   anything that talks to the game's servers.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. Never install into the game folder, never launch the game.
4. Never push to the upstream ZHMModSDK remote.

This mod calls engine functions that change game state, inside the user's game. A wrong address or a removed NPC is a
crash. When in doubt the probe does nothing and says why in the log.

## The user may be away

Take the sensible default on small things and note it in the report. Stop and ask only for an install or download, or a
change to the scope below. This task is approved: skip brainstorming and plan approval.

## Where the code lives

All mod code is in `C:\Users\superCookie\Desktop\hitman hacks` (`Mods/`, `sdk/`), pushed to `origin`. The SDK clone
`C:\Users\superCookie\projects\hitman-aim\ZHMModSDK` stays on branch `hitman-hack`. Build with `build-aim.bat`; output
is in the clone's `_build\x64-Release`. `PROJECT.md`, "Where the code lives", and `sdk/README.md` have the rest.

A new mod has to be listed in the SDK's CMake, as `Recorder` is. That is the only SDK change allowed: commit it in the
clone, regenerate `sdk/aimassist.patch`, never push from the clone.

Work in your own worktree: from the repo run `gwt new glow`, and `gwt land glow` when done. `build-aim.bat` run from a
worktree points the clone's build at that worktree, so after landing build once more from the main folder. Don't edit
`PROJECT.md`: put the entry you would have added at the end of your report. Another agent (lab pictures) may be working
at the same time; it doesn't touch `Mods/` or `sdk/`.

## Read first

- `docs/research/chams.md`, all of it.
- `Mods/Recorder` and `docs/reviews/lab-record-impl.md`: a small separate mod, its build and address checks before a
  call, its keys, its on-screen text and how it picks the NPC nearest the crosshair.

## Verified and not

Read in the 3.300.1.0 exe (RVAs), never run:

- `ZLinkedEntity` slot 75 (`0x11C7A60`) sets an override glow type and remembers the old one; slot 76 (`0x11C7AA0`)
  puts it back.
- The NPC's model is at actor `+0xD0` (`m_pGeomLinkedEntityInterface`).
- With Instinct off, types 19 to 24 and 28 to 30 pass. Colours belong to the type, on `ZRenderGlobalEntity`.

Not checked: the signatures of slots 75 and 76, what the pointer at `+0xD0` really is (check its vtable), which thread
the calls are safe on, how to reach the live `ZRenderGlobalEntity`, and the colours and distances of these types in a
normal level. Re-read in the exe copy whatever you call; don't take the research note's word for it.

## The task

1. A new mod, `Mods/GlowProbe`. `AimAssist` and `Recorder` stay untouched.
2. Off at every start. Nothing happens until a key is pressed.
3. One key puts the override on the NPC nearest the crosshair, and pressed again steps that NPC through types 24, 23
   and 19. One key puts every override back. Pick keys that the game, the SDK and our mods don't use (F5 to F8 are the
   recorder's, F11 hides the SDK UI).
4. On screen: the type, the NPC, the distance, and what to do next. `hide_sdk_menus = true` is set.
5. Before any call: game build, the object's vtable and both slot addresses. Any mismatch turns the probe off with a
   reason.
6. Never call on a stale pointer: keep NPCs by a reference you can check, not a raw pointer, and drop them on death of
   the object, level change, restart, load and unload of the mod. Say for each what happens to the override.
7. Weapons and held items are a separate object. Leave them out and say so.
8. **Colour and distance.** If nothing shows, the type may simply have no colour or a short range. Find out how to read
   them and log them. If you can reach them safely, one key sets a bright colour and a long distance for the current
   type and another puts the old values back. If you can't, say what you tried. Don't guess an address.
9. Log every call with type, NPC and result, so a failed look can be explained afterwards.

## Constraints

- No hooks on game functions unless there is no other way to call safely; if you need one, say why.
- No game-memory writes other than through the calls above.
- No downloads, no new dependencies, no install.

## Done

- `build-aim.bat` says BUILD OK. `tools\lab\run.bat` passes.
- An off-game check of the parts that can be checked without the game, and a list of what only the game can show.
- An in-game test script for the user, under 5 minutes, one mission, offline: each step, what they should see, what to
  write down. The table in `docs/research/chams.md` ("With Instinct off") says what to look at. Tell them to stop and
  close the game on anything odd.
- Install and rollback steps (with the SHA-256, the `mods.ini` line and a backup) for Agent 0. Don't run them.

## Stop and ask

If an address or signature can't be confirmed in the exe, or the override turns out to need a write you can't undo.

## Report

`docs/reviews/glow-probe-impl.md`: a short plain-English summary first, then the test script, install and rollback,
what is untested, and a self-check: null checks on each pointer, loop bounds, no raw pointers kept across frames, no
allocation in per-frame code, every write to the game listed and justified, files touched. Agent 2 reviews this before
any install, so name the diff range. Small commits, plain messages, no AI attribution or trailers, signing on, pushed,
clean tree. Finish with a few lines the user can read on a phone.
