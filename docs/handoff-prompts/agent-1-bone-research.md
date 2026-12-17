# Agent 1: bone data research (reverse engineering, read-only, no feature code)

Paste this whole file as the first message of a fresh session.

## 1. Role and stakes

You are Agent 1 on "Hitman Hacks", acting as a **reverse-engineering researcher** this time, not an implementer. You
have no memory of this project; this file is everything you know. Your job: find out how the game stores each NPC's
**bone (skeleton) positions** in memory, specifically the head bone first, then the full skeleton, and write down
exactly how a mod can read them each frame. You deliver a research document. You do **not** write feature code, do not
edit the SDK clone, and do not run or modify the game.

Why it matters: the aimbot currently aims at "foot position + 1.65 m", which misses seated, crouched and lying NPCs.
A box ESP exists; the user wants a bone/skeleton ESP and a head-accurate aimbot. Both are blocked on one thing: where
the bone transforms live and how to read them. If you hand back a wrong offset presented as fact, the next agent
builds on it and the game crashes or draws garbage. A clearly labelled "not found" is a good result. An unlabelled
guess is a bad one.

## 2. Project context and ground rules (verbatim)

Project: a single-player, offline-only aimbot and box ESP for HITMAN World of Assassination, built as an internal DLL
mod on the open-source ZHMModSDK (C++ mod loader and SDK, upstream `OrfeasZ/ZHMModSDK`). The user does not write C++;
agents write and review the code and the user tests in-game.

1. **Offline / single-player only.** Never touch online features: Elusive Targets, leaderboards, server-side
   progression, anything that talks to the game's servers. Don't help build, ship or share anything that works
   online.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. **Never install into the game folder** unless the user says so. Build output stays in the build folder until the
   user asks for an install.
4. Never push to the upstream ZHMModSDK remote. It is someone else's repo.
5. If a request would cross rule 1, say so plainly and stop.

Extra rules for this task:

- Analysis is **static and read-only**. Never write to, patch, rename or run `HITMAN3.exe`. Analyse a **copy**
  (section 3). Do not attach a debugger or injector to a running game. Do not launch the game.
- No network use except what REA itself needs. Don't download anything else without asking.
- Don't contact or probe any game server. The exe is only read as a file.

## 3. Environment

- Game exe (the original, never touch): `C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail\HITMAN3.exe`.
  Version **3.300.1.0**, SHA-256 `2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F`.
  Check the hash before you start. If it differs, the game updated: stop and tell the user.
- Work on a copy: create `C:\Users\superCookie\projects\hitman-aim\re-work\` (outside this repo, outside the game
  folder) and copy `HITMAN3.exe` there. Verify the copy's hash matches. All Ghidra projects and exports go in that
  folder.
- Notes repo (where your deliverable goes): `C:\Users\superCookie\Desktop\hitman hacks`, branch `main`.
- SDK clone (read-only for you): `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`, branch `aimbot`, base
  `a3e3621f`. Headers: `ZHMModSDK\Glacier\*.h`. Patterns: `ZHMModSDK\Src\Functions.cpp`. Do not edit anything there.
- Tool: **REA** (Reverse Engineer Anything, `github.com/morluto/rea`), installed as an MCP server and a skill
  (`reverse-engineer-anything`) for Claude Code. After a restart of Claude Code its tools appear. It drives an
  analysis engine, here **Ghidra** (needs JDK 25 or newer and Ghidra 12.2 or newer, `GHIDRA_INSTALL_DIR` set). If REA
  reports no engine is configured, **stop and tell the user**; don't install Java or Ghidra yourself without asking.
- Windows 11, PowerShell or Git Bash. Use Windows paths for anything the user must run.

## 4. Verified facts versus assumptions

**Verified** (seen working in-game on 3.300.1.0 with our SDK build):

- `ZActor` / `ZSpatialEntity::m_mTransform.Trans` (offset 0x20) is the NPC's foot position in world metres, Z up.
- `IActor::IsAlive()` (vtable slot 11) works; dead NPCs report not alive.
- Camera read via `GetCurrentCamera()`; forward = -ZAxis. World-to-screen works.
- Actor array walk works. NPCs are `ZActor` instances found through the SDK's actor list.

**From SDK headers, NOT verified in-game, may have shifted** (the pattern scan can't see struct offsets):

- `ZActor::m_pAnimatedActor` at 0x10B8, type `ZAnimatedActor*`, forward-declared only (`Glacier/ZActor.h:25,227`).
- `ZHM5BaseCharacter::m_pMorphemeEntity` at 0x88; `m_pRagdollHandler` at 0x68; `m_pGeomLinkedEntityInterface` at 0xC8
  (`Glacier/ZHM5BaseCharacter.h:106-111`). These shifted by 8 in upstream commit `532bce77` (3.280).
- `ZMorphemeEntity::m_BoneAnimatorInfo.m_pBoneData` at 0xE0, type `ZAnimationBoneData*`, undeclared
  (`Glacier/ZMorpheme.h:14-18,36-47`).
- `BoneId_Enum::HEAD = 7`, `HEAD_ATTACHER = 140` (`Glacier/Enums.h:39,48,181`). **No code uses them.** Don't assume they
  index any runtime array.
- `ZRagdollHandler_ApplyImpulseOnRagdoll(..., boneIndex, ...)` exists as an SDK pattern (`Functions.h:145-147`), and
  a mod comment says `// head = 11` for the ragdoll bone index (`Mods/Clumsy/Src/Clumsy.cpp:283`). One 2023 comment is
  thin evidence.
- Bone-attach entity classes exist (`ZActorBoneAttachEntity`, `ZBoneAttachEntity`, `ZHeroBoneAttachEntity`;
  `Glacier/Enums.h:9370,9502,10493,11106`). Whether an NPC head bone can be reached through one is unknown.

**Leads, unverified** (from a public third-party write-up of another HITMAN mod, built for game 3.280.0.0, so all
its addresses are stale):

- The game's animation uses a Morpheme-style system. Bone transforms are built in **pose space** (relative to the
  character) inside the animation post-process. The pose is **one frame ahead** of the entity matrices a frame-update
  hook reads.
- That mod hooked `ZHitmanMorphemePostProcessor_UpdateWeaponRecoil` (an SDK hook, **47's** animation, not NPCs) and
  edited bones there.
- A runtime `ZHeroBoneAttachEntity` on bone name `l_hand_attacher` kept an item on 47's hand. Bone names must match
  exactly: 20+ guesses, one worked.
- Rig bone names seen in the exe by that author include `l_hand_attacher`, `l_offhand_attacher`. NPC rigs probably use a
  similar naming scheme (a `head` or `head_attacher` name is a guess).

Treat every row above as a lead to confirm, not a fact.

## 5. The task

Answer these questions, in this order, with evidence for each. Stop at the first question you can't answer and
report it; a partial answer with proof is worth more than a full answer with guesses.

**Q1. Where does an NPC's animated skeleton live?**
Starting from a `ZActor` (the type our code already holds), find the pointer chain to the object that holds the
current per-bone transforms. Check the header offsets above against the 3.300.1.0 code. For each pointer, find at
least one instruction in the exe that loads it (for example `mov rax, [rcx+0x10B8]`) and name the function it is in.
Report the chain as `ZActor -> +0x?? -> +0x?? -> bone array`, with each link's evidence.

**Q2. What does one bone look like, and where is the array?**
Element stride, transform layout (matrix or quaternion + translation, how many floats), the bone count field, and the
coordinate space (pose space relative to the actor root, model space, or world). If it is pose space, give the
conversion to world space we would need (use `m_mTransform` of the actor, say what is known about scale and handedness).
Say whether the array is double-buffered (one frame ahead vs. current) and which buffer a game-thread read should use.

**Q3. Which index is the head?**
Find the bone name table (strings like `head`, `neck`, `spine`, `pelvis`, `*_attacher`) and how an index maps to a name
for NPC rigs. Report the index for head, neck, chest, pelvis, shoulders, elbows, hands, hips, knees, feet if they are
reachable. Say whether indices are the same for all NPC rigs or per-rig, and how to look an index up by name at runtime
if they vary. Compare with `BoneId_Enum` (HEAD = 7) and the ragdoll index (11) and say which, if any, applies to this
array.

**Q4. How should a mod read it safely?**
Which thread the data is valid on. Whether the buffer can be null or stale (loading, scene unload, NPC dead,
ragdoll, not yet animated, culled far away). What to check before reading (null pointer, bone count, bounds on the
index, finite floats). Whether the data exists for NPCs that are off-screen or far away. Whether reading it takes any
lock or calls into game code (prefer plain memory reads; if a game function call is needed, give its address, a byte
pattern for it, and its signature).

**Q5. How would the pattern or offset survive an update?**
For each offset you rely on, give a byte pattern or the instruction that proves it, so it can be re-found after a
game update. Say which parts are fragile.

**Q6 (only if Q1-Q4 are solid): sitting/crouching/lying.**
Does the array show the pose (seated head lower than standing)? Reasoning from the code is fine; the user will confirm
in-game.

**Fallback route, only if Q1-Q2 fail after the budget:** investigate reading a head position via a bone-attach entity
(`ZActorBoneAttachEntity`). Report whether it is feasible without spawning entities; spawning is a write and is
**not** allowed without the user's approval, so just describe it.

### Useful anchors (how to start, not a script)

- The SDK already knows byte patterns for functions near this data. Read `ZHMModSDK\Src\Functions.cpp` for
  `ZHitmanMorphemePostProcessor_UpdateWeaponRecoil`, `ZRagdollHandler_ApplyImpulseOnRagdoll` and anything with
  "Morpheme", "Bone", "Animat" in the name. Resolve them in the Ghidra copy with those patterns and start reading
  there. `ZRagdollHandler_ApplyImpulseOnRagdoll` takes a bone index, so it must reach a bone table.
- Search the exe's strings for `head`, `l_hand_attacher`, `spine`, `pelvis`, `neck`, `_attacher`, and class names
  such as `ZAnimatedActor`, `ZAnimationBoneData`. Cross-reference from the strings to the code that uses them.
- MSVC RTTI may be present. Recover class names and vtables from it. Slot meanings come from the function bodies.
- The game's animation is likely built on a Morpheme-style runtime. Its public API names (rig definition, bone
  name lookup, transform buffers) may help you recognise structures. That is a guess; confirm in code.
- Walk functions linearly; unwind data covers only the start of a function. Report RVAs as RVAs (exe base +
  RVA), never absolute addresses.

## 6. Budget and stop conditions

- **Checkpoint after every question** (Q1, Q2, ...): append what you have to the deliverable and commit it (section 8).
  If the session dies, nothing is lost.
- **Budget: about 120 tool calls in total.** If you reach Q1 with no verified pointer chain after about 60 calls, stop
  and write up what you found, what you ruled out, and what you'd try next. Don't keep going to look thorough.
- **Stop and ask the user** if: REA or Ghidra isn't available; the exe hash doesn't match; Ghidra analysis would need
  more than a few GB of RAM or hours with no progress; anything would require running the game, a debugger, or
  touching online features; you find something that looks like anti-cheat or an online integrity check (note it,
  don't work around it).
- Don't spend calls on features other than skeleton data (no aim math, no UI).

## 7. Constraints

- Allowed to create: files under `...\re-work\` and the deliverable in the notes repo. Nothing else.
- Not allowed: editing the SDK clone, editing `HITMAN3.exe` or anything in the game folder, building the mod,
  installing anything into the game, new dependencies.
- No feature C++. If you want to show how a read would look, write it as a short pseudocode block in the document,
  clearly marked as untested.
- Don't write your conclusions into `PROJECT.md`; Agent 0 does that.

## 8. Deliverable and report format

Write `docs/specs/bone-data-research.md` in the notes repo, with these sections:

1. **Answer** (5 lines max): can a mod read an NPC's head bone position this way? yes / no / partly, and how
   confident (verified in code / plausible / guess).
2. **Pointer chain**: table with columns `step | offset | type | evidence (RVA + instruction) | confidence`.
3. **Bone array layout**: stride, transform format, space, count, buffering. Same evidence columns.
4. **Bone index table**: name, index, evidence. Say which indices you did not find.
5. **Read recipe (pseudocode, untested)** with the null and bounds checks, and the world-space conversion.
6. **Update survival**: byte patterns or anchor instructions for each offset.
7. **Risks and unknowns**: what could be stale, what needs the in-game probe to confirm, and the exact probe the user
   should run (what to print, what a correct result looks like, what failure looks like).
8. **What I did not verify**: list. Mark everything in the other sections as `verified in code`, `inferred` or
   `guess`. Never use "should work" without one of those.

Commit and push the notes repo after each checkpoint (small, casual commit messages, **no** Co-Authored-By or any AI
attribution, commits are signed already, never `--no-gpg-sign`, never force-push). End with a clean, pushed tree.

When done, your final chat message is 8 lines or fewer: the Answer line, the file path, the biggest open risk, and
your recommended next step (for example "Agent 1 builds the read-only bone probe, Agent 2 reviews it").

## 9. Definition of done

- `docs/specs/bone-data-research.md` exists, pushed, with every claim labelled by confidence.
- For the head bone: either a pointer chain with instruction-level evidence plus an in-game probe plan, or an explicit
  "not found" with what was tried.
- You didn't touch the game, the game folder, the SDK clone or any online feature.

Reminder of the hard constraints: offline only, read-only analysis of a copy, no running the game, no installing into
the game folder, never push to upstream, label guesses as guesses.
