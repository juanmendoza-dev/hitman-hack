# Agent 2: chams research

## Role

This time you are researching, not reviewing. The project is Hitman Hacks, a single-player, offline-only mod for HITMAN
World of Assassination, an internal DLL on ZHMModSDK. The user doesn't write C++.

Ground rules, never break them:

1. Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
   anything that talks to the game's servers.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. Never install into the game folder, never launch the game, never attach to it.
4. Never push to the upstream ZHMModSDK remote.

## What the user wants

Chams: an NPC the player can see is green, one blocked by a wall is red. Green and red are the defaults, both colours
changeable in the menu.

Research only. No feature code, no spec, no implementation plan. The question is: **can this be done, by which route,
and how sure are we?**

## Routes to compare

Don't assume one. Add any you find.

- The game's own Instinct NPC glow. Leads: `EDP_AllowInstinctGlow` and `UI_OPTION_GAME_INSTINCT_NPCGLOW` in the SDK's
  `Enums.h`.
- Changing material or shader parameters per NPC.
- Intercepting the D3D12 draws of NPC models and redrawing them with other depth and colour settings.
- Fallback: our own filled body shapes drawn over the skeleton the mod already reads.

For each route say:

- Does it show through walls?
- Can one NPC be coloured differently from another?
- Can half a body be green and half red, or only the whole NPC?
- Cost in frame time, and how likely it is to crash the game.
- What is unknown.
- What the test lab (`tools/lab`) could prove without the game, and what it couldn't. The user wants chams proven in
  the lab before trying it in the game.

"Half green, half red" or "one colour per NPC" is a choice for the user. Explain it, don't decide it.

## Where to start

- SDK clone, read only: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`, branch `hitman-hack`:
  `ZHMModSDK/Include/Glacier/ZRender.h` and `ZHMModSDK/Src/Rendering`.
- `Mods/AimAssist/Src/SkeletonEsp.cpp` (bones and drawing we have).
- `docs/reviews/lab-record-impl.md`, "Raycast findings" (how a wall might be detected). Those rays have never been run
  in the game.
- The exe copy `C:\Users\superCookie\projects\hitman-aim\re-work\HITMAN3.exe` (3.300.1.0). Static analysis only.
- Public sources on how Glacier 2 renders and how chams are done in D3D12 games, for offline use only.

## Output

`docs/research/chams.md`:

- A short plain-English summary first: possible or not, the best route, how confident you are.
- A comparison table of the routes, then details.
- Every claim marked **SEEN** (with the address or file and line) or **GUESS**.
- A ranked recommendation and the cheapest next experiment that would settle the biggest unknown.

The repo is public: no decompiled dumps and no game files in it. Short notes and addresses are fine.

## Git

Another session is committing to this repo at the same time. From `C:\Users\superCookie\Desktop\hitman hacks` run
`gwt new chams`, work there, and `gwt land chams` when done. Don't edit `PROJECT.md`. Don't build or run the lab.
Small commits, plain messages, no AI attribution, signing on, pushed, clean tree. Finish with a few lines the user can
read on a phone.
