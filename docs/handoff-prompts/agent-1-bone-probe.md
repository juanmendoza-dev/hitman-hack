# Agent 1: bone probe (read-only in-game probe, no feature code)

Paste this whole file as the first message of a fresh session.

## 1. Role and stakes

You are Agent 1 on "Hitman Hacks", acting as an **implementer** of one small thing: a **read-only probe mod** that
tests, in the running game, the static findings in `docs/specs/bone-data-research.md`. You have no memory of this
project; this file is everything you know. Agent 2 reviews your diff before the user runs it. The user runs it
in-game and pastes the log back.

The probe does **not** read a head position yet. The research could not prove which bone array holds an NPC's live
pose, or which index is the head. The probe's job is to **confirm or kill each link of the chain with a pass/fail
line**, so the next research pass knows what is true. A probe that prints "FAIL at step 3, here is what was there" is a
good result. A probe that crashes the game, or prints a confident wrong number, is a bad one.

Why it matters: the aimbot aims at "foot + 1.65 m" and misses seated, crouched and lying NPCs. A bone/skeleton ESP
and a head-accurate aimbot are both blocked on this data.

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

- The probe **only reads** game memory. No writes to game memory, no hooks, no detours, no calls into game code except
  the SDK calls named in section 5. No spawning entities. No changing input, camera or actor state.
- Do not launch the game. Do not run, patch or modify `HITMAN3.exe`. Do not attach a debugger.
- Do not touch the aimbot or ESP code. This is a separate mod (section 6).

## 3. Environment

- Game: HITMAN 3 / WoA **3.300.1.0**, exe SHA-256 `2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F`
  (`C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail\HITMAN3.exe`). Every RVA below is for this build.
  If the user says the game updated, stop: the RVAs are void.
- Notes repo (spec, review, this prompt): `C:\Users\superCookie\Desktop\hitman hacks`, branch `main`.
- SDK clone: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`. Existing branches: `aimbot` (latest, `4827dc27`,
  local only), `esp`, `probe`, `aimtest`, `master`. Create your branch **off `aimbot`**: `bonememprobe`. Local only,
  never push the SDK clone anywhere.
- Build: `build-aim.bat` in the SDK root (VS cmake + ninja, output `_build\x64-Release`, does **not** install).
  It prints `BUILD OK` on success.
- Research data and scripts (read-only for you): `C:\Users\superCookie\projects\hitman-aim\re-work\`
  (`HITMAN3.exe` copy, `text.asm` full disassembly, `scripts\`). Use it to double-check an offset, not to rewrite
  the research.
- Existing patterns to copy for style: `Mods/AimAssist/Src/AimAssist.cpp` (actor array walk, `OnDrawMenu`,
  `OnDrawUI`, `Logger::Info`, the SDK's `ZMemberDelegate` frame-update hook, `GetCurrentCamera()`).
- Windows 11, PowerShell or Git Bash.

## 4. What the research established (read the whole spec first)

Read `docs/specs/bone-data-research.md` fully before coding. The parts that drive the probe:

**Verified in code (disassembly):**
- `ZActor +0x10B8` = `ZAnimatedActor*` (can be null). Probably an AI animation controller, **not** the pose. Dead end.
- `ZMorphemeEntity` vtables: primary `0x1F3EC80`, `IMorphemeEntity` subobject `0x1F3EBB8` (at entity `+0x88`),
  `IBoneAnimator` subobject `0x1F3EB88` (at entity `+0x90`).
- Entity `+0xE0` = `ZAnimationBoneData*` (vtable `0x1F12268`), probably the **rig resource**, not the live pose.
- Entity `+0x150` = `ZMorphemeNetworkInstance*` (vtable `0x1F37370`).
- Network instance `+0x18` = X. X`+0x10C` = busy flag (game spins while it is 1, so another thread writes). X`+0x110` /
  `+0x118` = begin / end of an array of **32-byte entries**: `float rot[4]` (quaternion x,y,z,w) then `float pos[4]`
  (x,y,z,pad). Entries are **parent-relative**.
- `BoneModelSpace` at `0xE70320` composes model space by walking a `int32` parent table until parent == 0.
- `GetBoneID(registry, ZString*)` at `0xE71000`, registry singleton at `0x316C5E0`. "head" should give **7**, junk
  gives `-1`. It **takes a lock**, so call it once, never per frame.

**Not verified (this is what the probe tests):**
- That `ZHM5BaseCharacter +0x88` (`m_pMorphemeEntity`, `ZEntityRef`) / `+0x90` (interface pointer) is the NPC's
  morpheme entity on 3.300.1.0. No code evidence found.
- That X`+0x110..0x118` is the NPC's **current animated pose**, and that each NPC has its own.
- Bone count agreement between the network array and `ZAnimationBoneData +0xB0`.
- Which array index is the head (7 is a **global ID**, not the array index). The remap is **not found**.
- World-space conversion (actor `m_mTransform` vs bone 0's own entry).
- Behaviour for dead, ragdolled, culled or far NPCs.

## 5. The task: build the probe

One mod, one ImGui window, read-only, game thread only. Offsets are constants in one block at the top of the file,
each with a one-line comment giving its evidence RVA from the spec, so a later update means editing one place.

**5.1 Module base.** `base = (uintptr_t)GetModuleHandleW(nullptr)`. Compute vtable addresses as `base + RVA`.

**5.2 Step table, per selected NPC.** The user picks the NPC: use the **nearest alive actor to the camera** by default,
with a "next actor" button. For that actor, run the steps below **in order**, each printing `PASS` / `FAIL` and the raw
values. **Stop at the first FAIL for that NPC** and show what was found, so a failure is informative.

| # | check | pass condition |
|---|---|---|
| 1 | `iface = *(void**)(actor + 0x90)` non-null and readable | vtable at `*(uintptr*)iface == base + 0x1F3EBB8` |
| 2 | `ent = iface - 0x88` | `*(uintptr*)ent == base + 0x1F3EC80` |
| 3 | `*(uintptr*)(actor + 0x88) - 8 == ent` | equal (the SDK `ZEntityRef` rule: `m_pObj` = base + 8). On mismatch print both values, do not fail the whole run |
| 4 | `net = *(void**)(ent + 0x150)` | vtable `== base + 0x1F37370` |
| 5 | `bd = *(void**)(ent + 0xE0)` | vtable `== base + 0x1F12268` |
| 6 | `X = *(void**)(net + 0x18)` non-null | readable; print `*(int*)(X + 0x10C)` |
| 7 | `begin = *(uintptr*)(X + 0x110)`, `end = *(uintptr*)(X + 0x118)`, `n = (end - begin) / 32` | `(end - begin) % 32 == 0`, `n` between 20 and 400; print `n` and `*(uint32*)(bd + 0xB0)` |
| 8 | sample entries `[0]`, `[1]`, `[7]`, `[n-1]` | all 8 floats finite; quaternion length within 1.0 +- 0.05 |

Print the raw rot and pos for each of those four entries. Never read index `n` or beyond: the research saw an extra
entry at index `count`, but its meaning is a guess.

**5.3 Safe reads only.** Every dereference goes through one helper that checks the pointer is non-null, 8-byte
aligned for 8-byte reads, and that the range is readable. Use `VirtualQuery` (state `MEM_COMMIT`, protect readable, not
`PAGE_GUARD`/`PAGE_NOACCESS`) and, in addition, wrap the whole probe body in `__try`/`__except` (MSVC SEH, in a
function with no C++ objects needing unwinding) so a bad pointer prints `FAULT at step N` instead of killing the game.
Do not read more than 64 KB in any one go, and never read the array if `n` fails the range check in step 7.

**5.4 Busy flag.** If `*(int*)(X + 0x10C) == 1`, skip that frame's read and say "busy" (retry next frame). Sample
the array **once per frame from `OnFrameUpdate`** (or the SDK's equivalent frame callback `AimAssist` uses), not
from the UI draw callback, copy the 4 sampled entries into the mod's own struct, and draw from the copy. After
copying, re-read the busy flag and discard the sample if it changed from 0 to 1 or X/begin/end changed (torn-read
guard, inferred, label it as such in the code comment).

**5.5 Head-ID check (one-time, game call).** A button "Resolve head ID" that calls `GetBoneID` **once**:
`int (__fastcall*)(void* reg, const ZString* name)` at `base + 0xE71000`, `reg = base + 0x316C5E0`, name `"head"`;
then again with `"zzz_not_a_bone"`. Print both results (expect **7** and **-1**). A button press only, never per
frame, because it takes a lock. Guard with `__try`. If either result is wrong, print it and do nothing else with it.
If building the `ZString` is not possible with SDK headers, say so in the report and skip this check; do not invent
a layout.

**5.6 Pose-motion check (the part that proves "live").** A "Record 3 s" button. For the selected NPC, record
`pos` of entries `[1]` and `[7]` (and `[n/2]`) each frame for about 3 seconds into a small fixed array (cap 400
frames), then print: min and max of each component, and the number of frames where the busy flag was 1. A **live
animated** array changes over time for a moving or idle-animating NPC; a bind pose stays **exactly constant**.
Print the verdict as data ("constant", "changed by up to X"), not as a conclusion.

**5.7 Candidate head index scan (diagnostic only, clearly labelled).** Because the head index is unknown, add a
table that composes the **model-space** position for **every** index `i` in `[0, n)` using the parent table, if and
only if a parent array is found. **The parent table location is not known**, so skip this unless step 8 passes and
you can show the evidence for where it lives; otherwise print "parent table not located" and instead show the **local**
`pos.z` of every entry in a scrollable table so the user can eyeball which entry is highest when standing. Mark this
table "diagnostic, not the head". Do not choose an index for the user.

**5.8 Output.** An ImGui window "Bone probe" with: selected actor id and distance, the step table with PASS/FAIL
colouring, the sampled entries, the buttons above, and **"Dump to log"** which writes the same text with
`Logger::Info("[BoneProbe] ...")` in plain lines, so the user can paste the log into chat. Include in the dump:
game build string if available, base address, the offsets constants used, and the step results. No emojis.

## 6. Where the code goes

- A **new mod** `Mods/BoneProbe/` (`CMakeLists.txt` copied from `Mods/AimAssist/CMakeLists.txt`, `Src/BoneProbe.cpp`,
  `Src/BoneProbe.h`), plus one line adding `BoneProbe` to the root `CMakeLists.txt` `MODS` list. Do not edit
  `Mods/AimAssist/**`. A separate DLL keeps the aimbot unaffected and lets the user remove the probe by deleting one file.
- Keep it small. No config persistence, no hotkeys beyond what the window needs, no feature code (no aiming, no
  drawing on the world, no skeleton lines). A single `.cpp` of a few hundred lines is the target.
- Follow the existing style of `AimAssist.cpp` (naming, `Logger`, SDK delegates).

## 7. Constraints

- Allowed to create or edit: `Mods/BoneProbe/**`, one line in the root `CMakeLists.txt`, and files in the notes repo
  named below.
- Not allowed: touching `Mods/AimAssist/**`, any other mod, SDK core files, the game folder, new third-party
  dependencies, writes to game memory, hooks, game function calls other than `GetBoneID` (5.5).
- Commit on `bonememprobe` in small steps (skeleton and build, safe-read helper, step table, record/scan, dump).
  Commit messages casual, human, **no** Co-Authored-By or AI attribution, commits are signed already, never
  `--no-gpg-sign`. The SDK clone stays local, never pushed.

## 8. Verification before you hand off

1. `build-aim.bat` ends with `BUILD OK`, with no new warnings from `BoneProbe` code. Quote the last lines.
2. Re-read your diff against section 2 and section 5: confirm no write to game memory, no hook, no call except 5.5,
   no read past `n`, every dereference through the safe helper.
3. Check each offset constant against the spec table (name the spec row). If a number in this prompt disagrees with
   the spec, the spec wins; tell the user.
4. You **cannot** test it in-game. Say so. Do not claim it works.

## 9. Deliverables and report

1. The mod on branch `bonememprobe` (local) and the built DLL path in `_build\x64-Release\` (not installed).
2. `docs/specs/bone-probe.md` in the notes repo (commit and push): what the probe checks (a copy of the step
   table), what each result means, the exact in-game test script for the user (section 10), the offsets and their
   spec rows, and a "what this does not prove" list.
3. Final chat message, 8 lines or fewer: build result, branch and last commit, DLL path, the biggest risk, and the
   next step ("Agent 2 reviews `<base>..<head>`, then the user installs and runs the probe").

Notes repo: commit and push `docs/specs/bone-probe.md` and nothing else; small casual message, no AI attribution,
never force-push. End with a clean, pushed notes tree.

## 10. In-game test script (put this in `bone-probe.md`, short and plain, the user is not a programmer)

1. Install is **Agent 0's / the user's call**, not yours. Do not copy the DLL into the game folder.
2. In a **single-player offline** mission, stand within a few metres of one idle NPC. Open the Bone probe window.
3. Press "Dump to log", paste the log lines back.
4. Press "Resolve head ID", paste the two numbers.
5. Press "Record 3 s" while the NPC idles or walks, paste the result.
6. Repeat 2-3 for a **seated** NPC, then a **dead/ragdolled** one (steps 1-5 must not crash).
7. If the game crashes at any point, say what you pressed last and send the newest `ZHMModLoader.log`.

How to read results: all of steps 1-8 PASS and "changed" in the motion test = the chain is real and live, and the next
research pass finds the head index. FAIL at step N = the chain breaks at link N, send the dump. "constant" = that array
is a bind pose, not the live pose.

## 11. Stop and ask

Stop and ask the user if: the SDK clone is not on a clean `aimbot` base; the build cannot be made to pass without
editing anything outside section 7; the SDK has no safe way to get the actor array or frame callback you need;
anything would need a hook, a write, or a game call beyond 5.5; you see something that looks like an online or
integrity check.

## 12. Definition of done

- The `BoneProbe` mod builds clean, diff touches only the allowed files, and every dereference is guarded.
- `docs/specs/bone-probe.md` exists, pushed.
- The report says plainly: built, not run in-game, not reviewed yet.
