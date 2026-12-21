# Part B of 3: do the camera, crosshair and walking depend on the player model's facing?

You have no memory of this project; this message is everything you know. You are a code-reading assistant. You write
no code for the game, you change nothing except one notes file.

## Context
Hobby modding of a single-player game the user owns (HITMAN World of Assassination, Steam, `HITMAN3.exe` 3.300.1.0),
using the public open-source mod loader ZHMModSDK (github.com/OrfeasZ/ZHMModSDK). The mod is offline and personal, and
nothing will be shared. The feature being studied is a visual gimmick: the player character's model turns in place on
the user's screen while the camera stays put. This is read-only study of the user's own copy. No online features are
involved.

## Prerequisite
Read `docs/specs/spin-part-a.md` first if it exists (it lists the fields that hold the model's facing). If it does not
exist yet, use the SDK headers and the earlier notes below to pick the candidate fields yourself and say so.

## Questions
Q3. For each of these, does it read the model's facing field(s), or something else (camera entity, separate aim yaw)?
 (a) the third-person camera position and direction, (b) the crosshair or aim ray, (c) the walking direction,
 (d) any other player logic that would visibly break if only the model turned. If aim or walking does read the model's
 facing, the gimmick is not possible as described: say what extra work would be needed.
Q4. Does any NPC logic (AI facing or visibility checks) read the model's facing? A few tool calls at most. The user
believes it does not.

## How to work
- Analyse the file copy `C:\Users\superCookie\projects\hitman-aim\re-work\HITMAN3.exe` (check SHA-256 is
  `2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F`; stop and say so if not). Do not run the game.
- Reuse the earlier notes `docs/specs/bone-data-research.md` and `docs/specs/bone-head-index-research.md` in
  `C:\Users\superCookie\Desktop\hitman hacks`, and the listings in `...\hitman-aim\re-work\` (`text.asm`, `scripts`).
  If Ghidra runs out of memory, use that listing and `pefile` instead.
- SDK headers and mods that already read the camera and player (hints only): `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone\`,
  `ZHMModSDK\Include\Glacier\` and `Mods\AimAssist\Src\AimAssist.cpp` (search `GetPlayerSpatial`).
- Tag every claim: [SEEN] (give RVA or file and quote the bytes or lines), [INFERRED] (say from what), [GUESS] (only in
  an "unknown" section). Unknown beats a confident guess.
- About 60 tool calls. Stop and ask if something is unclear.

## Deliverable
Write `docs/specs/spin-part-b.md` in `C:\Users\superCookie\Desktop\hitman hacks`: answers to Q3 and Q4 with tagged
evidence, a "weakest claims" list (up to three), and what you could not determine. Commit and push it with a short
plain commit message. Reply in chat in four lines: Q3 answer, Q4 answer, weakest claim, file path.
