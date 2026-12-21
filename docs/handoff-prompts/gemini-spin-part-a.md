# Part A of 3: where does the player model's facing live, and who updates it?

You have no memory of this project; this message is everything you know. You are a code-reading assistant. You write
no code for the game, you change nothing except one notes file.

## Context
Hobby modding of a single-player game the user owns (HITMAN World of Assassination, Steam, `HITMAN3.exe` 3.300.1.0),
using the public open-source mod loader ZHMModSDK (github.com/OrfeasZ/ZHMModSDK). The mod is offline and personal, and
nothing will be shared. The feature being studied is a visual gimmick: the player character's own model turns in place
on the user's screen. Before building it we want to understand how the game stores and updates the character's facing.
This is read-only study of the user's own copy, for modding compatibility. No online features are involved.

## Questions
Q1. Where is the visible model's orientation stored? The player entity is `ZHitman5`. Is it the entity transform
(`ZSpatialEntity::m_mTransform`, offset `0x20`, a 4x3 matrix), a separate character or animation structure, or the
skeleton's root bone? List each candidate field with its offset and what reads it.

Q2. Who updates it, and how often? Does the game rewrite it every frame (from movement, input or animation)? Would a
value set from a mod survive until the frame is drawn? Name the update function and the earliest point after it where
a mod could change the value before drawing.

## How to work
- Analyse the file copy `C:\Users\superCookie\projects\hitman-aim\re-work\HITMAN3.exe` (check SHA-256 is
  `2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F`; stop and say so if not). Do not run the game.
- Reuse the earlier notes `docs/specs/bone-data-research.md` and `docs/specs/bone-head-index-research.md` in
  `C:\Users\superCookie\Desktop\hitman hacks`, and the listings in `...\hitman-aim\re-work\` (`text.asm`, `scripts`).
  If Ghidra runs out of memory, use that listing and `pefile` instead.
- SDK headers (hints only, offsets may differ): `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone\ZHMModSDK\Include\Glacier\`
  (`ZSpatialEntity.h`, the `ZHitman5` and `ZCharacter` headers).
- Tag every claim: [SEEN] (you saw it; give RVA or file and quote the bytes or lines), [INFERRED] (say from what),
  [GUESS] (only in an "unknown" section). Unknown beats a confident guess. For any function you name, give its RVA and
  a byte pattern (`??` for variable bytes) that is unique in `.text`, and say how you checked.
- About 60 tool calls. Stop and ask if something is unclear.

## Deliverable
Write `docs/specs/spin-part-a.md` in `C:\Users\superCookie\Desktop\hitman hacks`: answers to Q1 and Q2 with tagged
evidence, a "weakest claims" list (up to three), and what you could not determine. Commit and push it with a short
plain commit message. Reply in chat in four lines: Q1 answer, Q2 answer, weakest claim, file path.
