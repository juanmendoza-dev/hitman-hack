# Researcher: can a local "spinning character model" mod work? (static analysis, read-only)

Paste this whole file as the first message of a fresh session. You have no memory of this project; this file and the
files it names are everything you know. You are the **researcher**. You do not write feature code and you do not modify
anything except your findings file.

## 1. What this is and why it matters

**Context, so the request is clear.** This is hobby game modding of a single-player game, the same kind of work done by
the open-source modding community around this game. The user owns a legitimate Steam copy of HITMAN World of Assassination
and is making a personal, **offline, single-player** mod for it. The mod loader is **ZHMModSDK**, a public open-source
project (GitHub, `OrfeasZ/ZHMModSDK`) that exists precisely so people can write mods like this. Nothing here involves
other players, online services, matchmaking, anti-cheat, DRM or piracy, and nothing will be distributed. Studying the
user's own copy of the game executable to understand how it works is ordinary interoperability research for modding, in
the same spirit as the SDK's own pattern files. This task is a read-only code-reading exercise: you write no exploit, no
bypass and no tool that touches anything outside a local single-player session.

Project: an offline single-player mod for HITMAN World of Assassination (`HITMAN3.exe`, version 3.300.1.0), built as an
internal DLL mod on ZHMModSDK. The feature being studied is purely cosmetic: Agent 47's own character model rotates
continuously on the user's own screen, as a visual gimmick (a "helicopter" spin), **offline only**. The camera, crosshair
and movement must not follow the spin. Before anyone designs or builds it, we need to know whether it is possible and how.
That is your job: **a feasibility study with evidence**. A wrong answer here wastes an implementer's day and can crash the
game, so a claim you cannot back is worth less than "unknown".

### Ground rules (verbatim)

1. **Offline / single-player only.** Never touch online features: Elusive Targets, leaderboards, server-side
   progression, anything that talks to the game's servers. Don't help build, ship or share anything that works online.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. **Never install into the game folder** unless the user says so. Build output stays in the build folder until the
   user asks for an install.
4. Never push to the upstream ZHMModSDK remote. It is someone else's repo.
5. If a request would cross rule 1, say so plainly and propose an offline alternative.

Extra: you analyse a **copy** of the game, never the installed one. You do not run the game. You do not write to game
memory or attach a debugger to a running game. No network use except what the REA tools need locally.

## 2. Questions to answer (the deliverable is answers plus evidence)

Q1. **Where is 47's model orientation stored?** The player is `ZHitman5` (header in the SDK, see section 4). Is the visible
model's facing taken from the entity's `ZSpatialEntity::m_mTransform` (offset `0x20`, a 4x3 matrix with axes and
translation), from a separate character or animation structure, or from the root bone of the skeleton? List every
candidate field you find with its offset and what reads it.

Q2. **Who writes it, and how often?** Does the game rewrite the orientation every frame from locomotion, input, animation
root motion or a camera-relative turn? Find the writers (xrefs) and say whether a value we set would survive a frame, or
be overwritten before render. If it is overwritten, name the function and the earliest point a mod could hook or write
**after** it and before rendering.

Q3. **Is the camera, aim or the player's movement derived from the model's orientation?** The third-person camera, the
crosshair ray and the walking direction must not turn with the spin. Say which of them read the
orientation field(s) from Q1, and which read something else (camera entity, a separate aim yaw). If aim or movement does
read the model's yaw, the spinbot as described is not possible without more work: say what that work would be.

Q4. **Does NPC behaviour read it?** (Does any AI "facing" or visibility logic use the model's yaw?) The user believes it
does not, which would make the spin purely cosmetic. Report what you find. This only matters for describing the feature
honestly; do not spend more than a few calls on it.

Q5. **What is the smallest safe way to do it from a mod?** Choose among: write the transform each frame at a chosen hook
point; hook a setter or a function (name it, give its RVA and a byte pattern that is unique in the exe, and say which
SDK facility would install it); change the skeleton's root bone rotation only; or something else. For the best option:
the exact fields to write, their units (a rotation matrix, a quaternion, Euler angles in degrees or radians), the
thread it must run on, and what must be kept in sync (for example the old transform's translation).

Q6. **What could go wrong?** Physics, collision shapes that turn with the entity, animation blending, the body twisting
while the camera stays, footsteps, cutscenes and loading (when must the spin switch off), saving and loading, and
anything that makes the user's own aiming wrong. One line each, with the evidence or "unknown".

## 3. Evidence rules (read this twice)

Every factual claim carries one of these tags, and you never use a tag you cannot support:

- **[SEEN]**: you saw it directly in the disassembly, decompile, header or strings. Give the RVA or file and line, and
  quote the instruction bytes or lines that show it.
- **[INFERRED]**: you reasoned it from [SEEN] facts. Say which ones and the reasoning in one or two sentences.
- **[GUESS]**: plausible but unsupported. Allowed only in the "unknown and suggested checks" section.

Quote real addresses, offsets and byte sequences. Do not round, do not "remember" what Glacier or Hitman engines usually
do, do not copy numbers from other games. A struct offset you cannot derive from code or the SDK headers is **unknown**.
If the SDK header and the binary disagree, report both. For any function you call "the setter" or "the writer", include its
RVA, its calling convention as far as you can see it, and a byte pattern (hex with `??` wildcards for relocations and
immediates) that you checked is **unique** in `.text` (use the REA search tools or a scan of the file; say how you checked
uniqueness). If you could not check, say so.

Give the **top five claims the implementer must re-check** a short "load-bearing claims" list. An Opus reviewer will
re-verify those with a few lookups, and a runtime probe will confirm them in-game before anything is written, so be
honest about confidence: a flagged weak claim is useful, a confident wrong one is harmful.

## 4. Where to start (verified, 2026-12-21)

- Game copy (analyse this, not the installed exe): `C:\Users\superCookie\projects\hitman-aim\re-work\HITMAN3.exe`.
  SHA-256 must be `2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F` (check it first and say so). PE
  timestamp `0x6B128685`.
- Earlier research for style and for what is already known, read it first:
  `docs/specs/bone-data-research.md` and `docs/specs/bone-head-index-research.md` (they used `pefile`, MSYS2 `objdump -M
  intel`, and a disassembly listing in `C:\Users\superCookie\projects\hitman-aim\re-work\` with `scripts\`, `scripts2\`,
  `text.asm`). Reuse them: they already map RTTI and vtables, which saves hours.
- **Ghidra warning from that research:** auto-analysis of the 28 MB `.text` had not finished and three requests died with
  `java.lang.OutOfMemoryError: Java heap space`. If you use REA/Ghidra, check the analysis state and the
  `GHIDRA_HEADLESS_MAXMEM` setting first, and if the memory is the limit, tell the user what to change (do not loop on a
  failing call). The `text.asm` listing and `pefile` are a working fallback. Use whichever answers the question.
- SDK source for field names and offsets (read-only): `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone`.
  Useful files: `ZHMModSDK/Include/Glacier/ZSpatialEntity.h` (`m_mTransform` at `0x20`, `static_assert`ed; a virtual
  `SetObjectToWorldMatrixFromEditor`; `GetObjectToWorldMatrix`), the `ZHitman5` and `ZCharacter` headers under
  `ZHMModSDK/Include/Glacier/`, `Mods/Hitmen/Src/Hitmen.cpp` and `Mods/Editor/Src/Components/EntityManipulator.cpp`
  (mods that already move entities), and `Mods/AimAssist/Src/AimAssist.cpp` (how we get the player spatial and the camera
  today: search `GetPlayerSpatial`/`s_Spatial`). The SDK headers are **hints, not proof**: struct offsets have moved between
  game versions before, so confirm any offset you rely on in the binary.
- Candidate starting points, all **unverified hypotheses**: the entity's transform setter virtuals in the
  `ZSpatialEntity` vtable; the code that writes the player's transform each frame (locomotion or "move" update of
  `ZHitman5`); the animation system's root-motion apply; the function the editor mod calls to move an entity (find it via
  `SetObjectToWorldMatrixFromEditor`'s implementation).

## 5. Budget and stop conditions

- About **150 tool calls**. Stop earlier if the answers are clear. Spend the first 20 on orientation (reuse the earlier
  scripts and listings), not on re-deriving the PE layout.
- Stop and tell the user (do not guess) if: the SHA-256 of the copy does not match; REA or Ghidra cannot give you a usable
  decompile or xrefs and the fallback cannot answer Q1 and Q2; you find anything that would touch online features; you
  would need to run the game or attach a debugger to continue.
- If a question cannot be answered statically, say exactly what runtime check would answer it (a read-only probe the mod
  could log, with the field and the expected change), instead of guessing.

## 6. Deliverable

Write `docs/specs/spinbot-research.md` in the notes repo (`C:\Users\superCookie\Desktop\hitman hacks`, branch `main`), with:

1. **Verdict** (first line): `POSSIBLE`, `POSSIBLE WITH CAVEATS`, `NOT POSSIBLE AS DESCRIBED` or `UNKNOWN`, plus one
   sentence. Then a plain-language paragraph for a non-programmer: what would be done, what could go wrong.
2. **Answers to Q1 to Q6**, each with tagged evidence.
3. **Recommended approach** (Q5) as a numbered plan an implementer could follow, and the **read-only runtime probe** to run
   first (what to log, what change proves the field is the model's facing).
4. **Load-bearing claims** (five, with the cheapest way to re-check each).
5. **Unknowns and suggested checks.**
6. **What you did and did not do**: tools used, calls spent, anything that failed (including Ghidra memory problems).

Commit and push the file to the notes repo. Small human commit message, no AI attribution, never force-push. Do not push
any SDK clone. Report back in chat in six lines at most: verdict, the answer to Q2 (does the game overwrite it), the
answer to Q3 (do camera and aim depend on it), the recommended approach in one line, the weakest claim, the file path.

Hard constraints again: read-only on a copy; every claim tagged and sourced; unknown beats a confident guess; nothing
online; no running the game.
