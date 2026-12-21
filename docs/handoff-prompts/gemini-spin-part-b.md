# Part B of 3: what else reads the player character's model rotation?

You have no memory of this project; this message is everything you know. This is a code-reading task. You write no game
code and change nothing except one notes file.

## Context
This is a hobby project on the user's own copy of a single-player, offline game (HITMAN World of Assassination, Steam,
`HITMAN3.exe` 3.300.1.0), using the public open-source mod loader ZHMModSDK (github.com/OrfeasZ/ZHMModSDK). Nothing is
shared and no online features are involved. The goal is a cosmetic effect for screenshots: the player character's model
rotates in place while everything else in the game behaves as normal.

Part A (`docs/specs/spin-part-a.md`) found where the model's rotation is stored (a linked entity at `[ZHitman5+0xC0]`,
quaternion at `+0x50`, world matrix cache at `+0x20`) and that the game's player update rewrites it every frame. Part B
asks the opposite question: **which other systems read that rotation?** If something important reads it, rotating only
the model would have side effects, and we need to know before going further.

## Questions
Q3. For each system below, does it read the model's rotation (the Part A fields), or does it use something else
(for example the camera entity or a separate yaw value)?
 (a) the third-person camera: position and direction,
 (b) the on-screen reticle and the direction of the player's held-item or throw targeting,
 (c) walking and movement direction,
 (d) anything else in the player code that would visibly misbehave if only the model rotated (animation, IK, attachments,
     collision capsule).
For each system that does read it, say what extra work would be needed to avoid the side effect, or say it can't be avoided.
Q4. Does NPC code (AI facing, vision cones) read the player model's rotation? A few tool calls at most.

## How to work
- Analyse the file copy `C:\Users\superCookie\projects\hitman-aim\re-work\HITMAN3.exe` (check SHA-256 is
  `2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F`; stop and say so if not). Do not run the game.
- Reuse `docs/specs/spin-part-a.md`, `docs/specs/bone-data-research.md` and `docs/specs/bone-head-index-research.md` in
  `C:\Users\superCookie\Desktop\hitman hacks`, and the listings in `...\hitman-aim\re-work\` (`text.asm`, `scripts`).
  If Ghidra runs out of memory, use that listing and `pefile` instead.
- The SDK headers in `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\Include\Glacier\` describe the camera and
  player classes (hints only, verify against the binary).
- Tag every claim: [SEEN] (give the RVA and quote the bytes or lines), [INFERRED] (say from what), [GUESS] (only in an
  "unknown" section). Unknown beats a confident guess.
- About 60 tool calls. Stop and ask if something is unclear.

## Deliverable
Write `docs/specs/spin-part-b.md` in `C:\Users\superCookie\Desktop\hitman hacks`: answers to Q3 and Q4 with tagged
evidence, a "weakest claims" list (up to three), and what you could not determine. Commit and push it with a short plain
commit message. Reply in chat in four lines: Q3 answer, Q4 answer, weakest claim, file path.
