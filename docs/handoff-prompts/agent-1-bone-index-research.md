# Agent 1: bone research pass 2, find the head index and the parent table (read-only, no feature code)

Paste this whole file as the first message of a fresh session.

## 1. Role and stakes

You are Agent 1 on "Hitman Hacks", acting as a **reverse-engineering researcher**, not an implementer. You have no
memory of this project; this file and the files it names are everything you know. You do **not** write feature code,
do not edit the SDK clone, and do not run or modify the game.

Pass 1 found the pointer chain to each NPC's live bone array and an in-game probe confirmed it. What is still missing
is what lets a mod turn that array into a **head position**. Two answers are needed:

- **A. Head index:** which array index is the head (and, for a skeleton ESP, which index is every other joint).
- **B. Parent table and root frame:** the `int32` parent index per bone for the NPC rig, and what transform converts
  the root-relative result to world space.

If you hand back a wrong index or offset presented as fact, the next agent builds the aimbot and ESP on it and the
game crashes or draws garbage. A clearly labelled "not found" is a good result. An unlabelled guess is a bad one.

## 2. Project context and ground rules (verbatim)

Project: a single-player, offline-only aimbot and box ESP for HITMAN World of Assassination, built as an internal DLL
mod on the open-source ZHMModSDK. The user does not write C++; agents write and review the code and the user tests
in-game. The aimbot currently aims at "foot + 1.65 m", which misses seated, crouched and lying NPCs.

1. **Offline / single-player only.** Never touch online features: Elusive Targets, leaderboards, server-side
   progression, anything that talks to the game's servers. Don't help build, ship or share anything that works
   online.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. **Never install into the game folder** unless the user says so. Build output stays in the build folder until the
   user asks for an install.
4. Never push to the upstream ZHMModSDK remote. It is someone else's repo.
5. If a request would cross rule 1, say so plainly and stop.

Extra rules for this task:

- Analysis is **static and read-only**, on the copy of the exe. Never write to, patch, rename or run `HITMAN3.exe`.
  Do not attach a debugger or injector to a running game. Do not launch the game.
- No network use except what REA needs. Don't download anything else without asking.
- Don't edit the SDK clone. Don't install anything.

## 3. Environment

- Original exe (never touch): `C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail\HITMAN3.exe`, version
  **3.300.1.0**, SHA-256 `2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F`. Check the hash first. If
  it differs, the game updated: stop and tell the user.
- Working copy already exists: `C:\Users\superCookie\projects\hitman-aim\re-work\HITMAN3.exe`. Verify its hash too.
  Existing scripts and the full disassembly listing: `re-work\scripts\` and `re-work\text.asm` (from pass 1; `pefile`
  and MSYS2 `objdump -M intel` work).
- Notes repo (your deliverable goes here): `C:\Users\superCookie\Desktop\hitman hacks`, branch `main`.
- SDK clone (read-only): `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`. Headers: `Glacier\*.h`. The probe
  source is `Mods\BoneProbe\Src\BoneProbe.cpp` on branch `bonememprobe`.
- Tool: REA with Ghidra. **In pass 1, Ghidra auto-analysis never finished and all REA requests failed with
  `java.lang.OutOfMemoryError: Java heap space`.** If that happens again, do not loop on it: say what setting is
  needed (`GHIDRA_HEADLESS_MAXMEM`, then an MCP restart) and **continue with `objdump` and Python**, which already
  produced everything in pass 1. Ask the user to change settings only at a stop point, not mid-task.
- Windows 11. PowerShell or Git Bash.

## 4. What you must read first

1. `docs/specs/bone-data-research.md` (pass 1). It has the verified chain, the 32-byte QV format, the parent-walk
   routine `BoneModelSpace` at RVA `0xE70320` (parent table `int32`, 0 = stop), the global bone name table, `GetBoneID`
   at `0xE71000`, and a long list of what was **not** verified (section 8). Do not redo what it already verified.
2. `docs/specs/bone-probe.md` and `docs/reviews/bone-probe.md` (what the probe checks and the reviewer's findings).
3. The in-game log: `docs/logs/2026-12-17-boneprobe-ZHMModLoader.log`. It holds two dumps with every bone's local
   position for two NPCs (`scan [i]` lines) and the 3 s recordings.

## 5. Verified in-game facts (2026-12-17, game 3.300.1.0, two NPCs)

Seen in the log, so treat as fact:

- The chain passes on both NPCs: actor `+0x90` is the IMorphemeEntity interface, entity = iface `-0x88`, network
  `+0x150`, `X = [net+0x18]`, array begin `X+0x110`, end `X+0x118`, 32-byte entries. Both have **n = 231** bones, and
  `bone data +0xB0` also says 231. Different NPCs have different array addresses (the array is per NPC).
- The array is live: rotations change over 3 s while the NPC idles; local translations stay constant. Over 1340
  frames: 0 busy, 0 torn, 0 failed.
- Entry `[0]` is rot (0,0,0,-1), pos (0,0,0): the root, identity.
- `GetBoneID("head")` = 7, junk name = -1. So global ID 7 = head. **Index 7 in the array is not necessarily the head.**

My own readings of the log (**unverified, test them, do not take them as given**):

- NPC 1 (idle, standing): entry `[1]` local pos is `(0.0525, 0.0196, 0.9435)`. A pelvis about 0.94 m above the root
  would fit global ID 1 = pelvis, with z up. Entries `[2]` to `[7]` then have small x offsets: 0.0777, 0.1142, 0.1267,
  0.1731, 0.0486, 0.0488. That reads like a spine chain along local x: spine, spine1, spine2, neck, neck1, head (global
  IDs 2 to 7). The sum is about 0.59 m on top of 0.94 m, a plausible head height. So on this rig the array order may
  equal the global ID order, at least at the start.
- NPC 2 (probably seated): entry `[7]` is at `(-0.0214, 0.2149, -0.1813)` with a constant rotation, which does not
  fit a head in a spine chain. Either NPC 2 has a different rig, or the order differs per rig, or `[7]` is something
  else there. This is the key puzzle: **is the global-ID-to-array-index mapping the same for every NPC rig, and if not,
  where does each rig store it?**
- Entry `[115]` is constant in both rotation and position on both NPCs: a fixed or helper bone.

## 6. The task

Answer in this order. Stop a question when it is answered or when you have spent about a quarter of your budget on it.

**Q1. Parent table.** Where is the `int32` parent index per bone for an NPC rig? Start from `ZAnimationBoneData`
(RTTI vtable RVA `0x1F12268`, count at `+0xB0`, a rig object at `+0x68` of RTTI `ZAnimationRig`, pose objects at
`+0xA0` and `+0xC0`) and from the callers of `BoneModelSpace` (`0xE70320`, 51 call sites; pass 1 looked at 12, all in
the hero post-processor). Look for a call site that is **not** the hero's: a generic one tells you which struct field
holds the parent array. Give the field path from `ZMorphemeEntity` and the element type, and say how a probe checks
it (for example: `parent[i] < i`, `parent[0]` is 0, no cycles, values in range, all `n` entries).

**Q2. Global ID to array index.** How does the game map a global bone ID (head = 7) to an index in an NPC's array?
Leads from pass 1: the `THashMap<int32,int32> charBoneMap` argument of the SDK hook
`ZHitmanMorphemePostProcessor_UpdateWeaponRecoil` (`0x312D70`): find **who builds that map** and from which struct;
and the actor virtual call at `[vtbl+0x3A8]` that `ZActorBoneAttachEntity` makes with a global ID after `GetBoneID`
(`0x50F716` to `0x50F726`). Give the field path to the map (or the function that does the lookup), and the lookup
algorithm (hash map layout, or a plain table). If the map lives in the rig resource, say so, because then the same
code works for every NPC rig.

**Q3. Per-rig difference.** Use the two dumps in section 5 to test the "same order for every rig" idea. If a table
from Q2 exists, say which index is the head for both NPCs. If it doesn't, say what is needed to tell (for example,
the name table in the rig, or a head-identifying test such as "the bone furthest along the parent chain from the
pelvis along +z").

**Q4. Root frame.** What converts the model-space result to world space? Options to check in code: the actor's
`m_mTransform` (offset `0x20` translation in `ZSpatialEntity`; the aimbot already reads this as the foot position),
the root bone's own QV, or something the animator applies. State the order of multiplication and whether the
quaternion needs the same convention as the parent walk. Say how a probe tells: the composed head height above the
foot should be about 1.55 to 1.75 m standing and 1.1 to 1.3 m seated.

**Q5 (only if budget remains). Dead NPCs.** Does the live array keep updating after death or ragdoll, or does the pose
come from the ragdoll handler (`ZHM5BaseCharacter+0x68`)? A short answer with a confidence label is enough. The
aimbot skips dead NPCs, so this is low priority.

## 7. Method and budget

- About **100 tool calls**. Commit a checkpoint of your notes every 20 or so calls.
- Prefer evidence from instructions and data. Quote the RVA and the instruction for every claim.
- Label every claim `verified in code`, `verified in data`, `inferred` or `guess`, as pass 1 did.
- Use Python or `objdump` freely for scanning; Ghidra only if it works. If you decompile, still quote the
  instruction-level evidence for each offset.
- Make every claim checkable by an **in-game probe** (section 8), because the user's in-game test is the free check.

## 8. Deliverable

New file `docs/specs/bone-head-index-research.md` (do not rewrite pass 1; link to it). Sections:

1. **Answer** in five lines: head index (or how to get it), parent table path, root frame, confidence, biggest gap.
2. **Chain and layout table** like pass 1: step, offset, evidence (RVA and instruction), confidence.
3. **Head index procedure**: exact steps a mod runs once per NPC rig and caches only for the frame (no pointers kept
   across frames). Pseudocode with bounds checks.
4. **Composition recipe**: pseudocode from the array and parent table to a world position. State units and
   conventions: coordinate system (the log suggests z is up), quaternion layout (x, y, z, w), multiplication order,
   handedness.
5. **Probe v2 spec** for the next in-game test (read-only, extending `Mods/BoneProbe`): what it prints, per-line
   pass or fail, and the expected values. It should print, for the selected NPC: head index, parent table sanity,
   composed head position, head height above foot, and the same for at least five other joints (hands, feet) so a
   skeleton can be eyeballed. Failure signs: NaN, values over 1e4, same value for every bone, head below the pelvis.
6. **Update survival**: byte patterns or RTTI anchors for any function or table you rely on, as in pass 1 section 6.
7. **What I did not verify**, and **risks** (threading, the busy flag, rigs that differ).

Commit and push to the notes repo. Small human commit messages, no AI attribution, never force-push. Do not push the
SDK clone anywhere.

## 9. Report back (in chat)

Six lines at most: answers to Q1 to Q4 in one line each, biggest gap, the path of the deliverable.

## 10. Stop conditions

Stop and ask the user instead of guessing if: the exe hash differs; REA or Ghidra needs a setting changed (and
objdump alone cannot answer the question); you find anything that would touch online features; a claim you would
build the recipe on has no instruction-level evidence.

Hard constraints again: static and read-only on the copy, nothing online, label every claim, a "not found" beats a
guess.
