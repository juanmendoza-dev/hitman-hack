# Part C of 3: the safest way to turn the model, and what could go wrong

You have no memory of this project; this message is everything you know. You are a code-reading assistant. You write
no code for the game, you change nothing except one notes file.

## Context
Hobby modding of a single-player game the user owns (HITMAN World of Assassination, Steam, `HITMAN3.exe` 3.300.1.0),
using the public open-source mod loader ZHMModSDK (github.com/OrfeasZ/ZHMModSDK). The mod is offline and personal, and
nothing will be shared. The feature is a visual gimmick: the player character's own model turns in place on the user's
screen while the camera stays put. No online features are involved.

## Prerequisite
Read `docs/specs/spin-part-a.md` and `docs/specs/spin-part-b.md` in `C:\Users\superCookie\Desktop\hitman hacks`. They
say where the facing is stored, who updates it, and what depends on it. Do not redo their work. If either is missing,
stop and tell the user.

## Questions
Q5. What is the smallest safe way for a mod to do it? Choose among: set the transform each frame at a chosen point;
hook a named function (RVA, a unique byte pattern, and which ZHMModSDK facility installs the hook); change only the
skeleton's root rotation; or something else. For the best option give the exact fields, their units (matrix,
quaternion, degrees or radians), the thread it runs on, and what must stay consistent (such as the translation).
Q6. What could go wrong? One line each, with evidence or "unknown": collision and physics shapes that turn with the
entity, animation blending, footsteps, cutscenes and loading screens (when must the effect switch off), saving and
loading, and anything that makes the user's own aiming wrong.

## How to work
- Static reading only, on the file copy `C:\Users\superCookie\projects\hitman-aim\re-work\HITMAN3.exe` (SHA-256
  `2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F`). Do not run the game.
- Same tags as the other parts: [SEEN] with RVA and quoted bytes, [INFERRED] with reasoning, [GUESS] only under
  "unknown". Any byte pattern must be checked unique in `.text`; say how.
- About 40 tool calls. Stop and ask if unclear.

## Deliverable
Write `docs/specs/spin-part-c.md`: verdict first line (`POSSIBLE`, `POSSIBLE WITH CAVEATS`, `NOT POSSIBLE AS
DESCRIBED` or `UNKNOWN`) plus a plain paragraph for a non-programmer; Q5 as a numbered plan; Q6; the five claims an
implementer must re-check and the cheapest way to check each; a harmless logging-only check to run in-game first.
Commit and push with a short plain commit message. Reply in chat in four lines: verdict, approach, weakest claim, path.
