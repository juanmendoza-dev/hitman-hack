# Agent 1: bone probe v2 (read-only in-game check of head index, parent table and world position)

Paste this whole file as the first message of a fresh session. You have no memory of this project; this file and the
files it names are everything you know.

## 1. Role and stakes

You are Agent 1, the **implementer**, on "Hitman Hacks". You extend an existing read-only probe mod so the user can
check, in-game, whether the bone data found by static research really gives a correct head position and skeleton for
every NPC. You write C++ (including some vector math), build it, and report. You do **not** change the aimbot or ESP,
do not install anything into the game folder, and do not write game memory.

Why it matters: the aimbot aims at "foot + 1.65 m", which misses seated, crouched and lying NPCs, and the user wants
a skeleton ESP. A later feature will read the head bone each frame. That feature is only safe to build if this probe
shows the offsets, the head lookup and the math are right. The probe must therefore **fail loudly and visibly** when
anything is wrong, and must never crash the game. Null and dangling pointers are the main risk in an injected DLL.
An agent will review your diff afterwards and will try to break it.

## 2. Project context and ground rules (verbatim)

Project: a single-player, offline-only aimbot and box ESP for HITMAN World of Assassination, an internal DLL mod on
the open-source ZHMModSDK (C++ mod loader, upstream `OrfeasZ/ZHMModSDK`). The user does not write C++; agents write
and review the code and the user tests in-game. Three agents: Agent 0 (planning), Agent 1 (you), Agent 2 (reviewer).

1. **Offline / single-player only.** Never touch online features: Elusive Targets, leaderboards, server-side
   progression, anything that talks to the game's servers. Don't help build, ship or share anything that works
   online.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. **Never install into the game folder** unless the user says so. Build output stays in the build folder until the
   user asks for an install.
4. Never push to the upstream ZHMModSDK remote. It is someone else's repo. Commits in the SDK clone stay local.
5. If a request would cross rule 1, say so plainly and stop.

Extra rules for this task:

- **No writes to game memory, no hooks or detours.** The only game calls allowed are the ones the probe already makes
  (`GetBoneID` on a button press, guarded; the SDK calls for picking the actor). List every call you add.
- **Never call the game's own head-lookup function at RVA `0x10FD0B0`.** On a miss it dereferences null. Re-implement
  the lookup yourself with checked reads (section 5).
- No new dependencies. Keep the diff inside `Mods/BoneProbe/`.

## 3. Environment

- SDK clone: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`. Create branch **`bonememprobe2`** off
  `bonememprobe` (head `292cfced`). Commit in small logical steps (commits stay local; never push the SDK clone).
- Mod: `Mods/BoneProbe/Src/BoneProbe.cpp` (about 920 lines) and `BoneProbe.h`. Read both fully before changing
  anything. Offsets sit in one constants block at the top of the cpp.
- Game: `HITMAN3.exe` **3.300.1.0**, exe PE timestamp `0x6B128685`. Compiler: Visual Studio 2026 (MSVC 14.50).
- Build (Git Bash): `PATH="$HOME/.cargo/bin:$PATH" RUSTUP_TOOLCHAIN=nightly cmd //c "C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\build-aim.bat"`.
  Without `RUSTUP_TOOLCHAIN=nightly` the SDK's Rust step fails, unrelated to your code.
  DLL output: `_build\x64-Release\Mods\BoneProbe\BoneProbe.dll`. Do not copy it anywhere.
- Notes repo (reports go here): `C:\Users\superCookie\Desktop\hitman hacks`, branch `main`. Commit and push there
  freely: small human commit messages, no AI attribution, never force-push.
- Do not run the game. The user tests it.

## 4. Read these first

1. `docs/specs/bone-head-index-research.md` (pass 2 research). **The source of truth for this task**: layout table
   (section 2), head index procedure (3), composition recipe (4), probe v2 spec (5), update-survival patterns (6),
   gaps (7). Pass 2 corrects pass 1 on the quaternion convention and the parent-walk stop.
2. `docs/specs/bone-data-research.md` (pass 1) for the chain you already read, but where it disagrees with pass 2,
   pass 2 wins.
3. `docs/specs/bone-probe.md` (what the current probe does) and `docs/reviews/bone-probe.md` (Agent 2's review:
   fix **B1**, the `GetBoneID` lock warning; fix the Lows only if the code is in lines you touch anyway).
4. The in-game log `docs/logs/2026-12-17-boneprobe-ZHMModLoader.log` (two NPCs, all 231 local positions each).

## 5. Verified facts versus assumptions

**Seen working in-game (2026-12-17, two NPCs):** the pass 1 chain steps 1 to 8: actor `+0x90` is the
IMorphemeEntity interface; entity = iface `-0x88`; network `[ent+0x150]`; `X = [net+0x18]`; array begin `X+0x110`,
end `X+0x118`, 32-byte entries; bone data `bd = [ent+0xE0]` (vtable RVA `0x1F12268`); bone count `[bd+0xB0]` = 231 =
network count. The array is per NPC and live. `GetBoneID("head")` = 7, junk = -1. Zero busy and torn frames.

**From static analysis only, never run in-game (this probe is the first test of every one of these):**

- Parent table: `int32*` begin `[bd+0x78]`, end `[bd+0x80]`, indexed by rig index; walk stops at `parent <= 0`.
  Exact size not confirmed (`>= n` is what you may require).
- Global bone ID to rig index: a `THashMap<int32,int32>` at `bd+0x128`: `u32 count` at `+0x00`, `u32 bucketCount` at
  `+0x08`, `u32* buckets` at `+0x10` (`0xFFFFFFFF` = empty), nodes at `+0x18`, 12 bytes each `{u32 next; i32 key;
  i32 value}`. Hash: FNV-1a 32 over the 4 little-endian bytes of the key (offset `0x811C9DC5`, prime `0x01000193`),
  `bucket = hash % bucketCount`. The head index is the value for key 7.
- Rig-to-global array (cross-check): TArray of `int32` at `bd+0xF8`; if bit 62 of the `u64` at `bd+0x108` is set the
  data is inline at `bd+0xF8`, otherwise data = `[bd+0xF8]`. `rig2global[headIdx]` should equal 7. Its length is
  inferred, so index it only with an index already checked `< n`.
- Composition (the game rotates by the **conjugate** of each parent quaternion; emulated from the game's own code):

```
Rot(q, v): u = q.xyz; c = 2 * cross(v, u); return v + q.w * c + cross(c, u);   // = rotate(conj(q), v)
p = pose[idx].pos.xyz; cur = idx;
loop: par = parent[cur]; if (par <= 0) break; if (par >= n || depth > n) fail;
      p = Rot(pose[par].rot, p) + pose[par].pos.xyz; cur = par;
world = p.x*W.XAxis + p.y*W.YAxis + p.z*W.ZAxis + W.Trans   // row-vector convention
```
  QV entry: `rot = (x,y,z,w)` at +0x00, `pos = (x,y,z,pad)` at +0x10 (pad is not 1; ignore it). Bone 0 is identity.
  Units are metres, z up (inferred).
- **World frame W:** the game uses the `m_mTransform` of the character's `ZLinkedEntity`. Whether the **actor's** own
  `m_mTransform` (the aimbot's foot position, `+0x20`) is the same matrix is **inferred**. This probe decides it
  (line 9). Check the SDK header for the exact matrix type and axis fields (`Glacier\*.h`, `ZSpatialEntity`), and
  state which you used.
- Height alone cannot tell the conjugate from the plain rotation on the pelvis (they differ by only 9 to 13 degrees
  there), so the probe must also check left/right symmetry (line 10b).

## 6. The task

Extend the probe with a **"Dump v2" button** and an on-screen v2 section, for the selected NPC (the existing
Next actor / Nearest alive selection stays). Keep every pass 1 step and its guards (vtable checks, `ReadValue` /
`CopyBytes`, `__try`, busy and torn re-check). Every new read goes through the same safe helpers.

Print one line per check, PASS or FAIL (with the numbers), in the window and in the log (`[BoneProbe2]` prefix):

| # | line | PASS when | FAIL signs |
|---|---|---|---|
| 1 | `bd`, `n = [bd+0xB0]`, network n | `n == network n`, 20..400 | mismatch |
| 2 | parent table: `beg`, `end`, `(end-beg)/4` | `>= n`; also print whether it is `== n` or `n+1` | `< n`, null |
| 3 | parent sanity: `parent[0]`; count of `parent[i] < i`; count of `parent[i] <= 0` for `i>0`; any `>= n`; any cycle (walk at most n steps); raw `parent[1..12]` | `parent[0] <= 0`, every value in `[-1, n)`, no cycles | values `>= n`, cycles, all equal |
| 4 | map header: `count`, `bucketCount`, `buckets`, `nodes` | `count` 1..4096, `bucketCount` 1..65536, pointers readable | zeros |
| 5 | rig index for global IDs head 7, pelvis 1, neck 5, l_foot 13, r_foot 21, l_hand 33, r_hand 58, l_upperarm 25, r_upperarm 50, l_forearm 29, r_forearm 54, l_thigh 8, r_thigh 16, l_calf 12, r_calf 20 | head in `1..n-1`; all found indices distinct | -1, duplicates |
| 6 | cross-check `rig2global[headIdx]` | `== 7` (if not, trust neither the map nor this array) | anything else |
| 7 | head parent chain: indices from head up to the root | reaches the pelvis index after a few steps | never reaches it |
| 8 | model-space head with the conjugate recipe (PASS or FAIL); also with plain `rotate(q, v)` as information only | conj: `p.z` 1.4..1.8 standing, 0.9..1.4 seated | NaN, `> 1e4`, head below pelvis |
| 9 | world head using the **actor** `m_mTransform`; print `head.z - foot.z` (foot = the actor's `Trans`) and the horizontal distance to the foot | 1.55..1.75 m standing, 1.1..1.3 m seated, horizontal `< 0.6 m` | `> 2.2 m` or `< 0.3 m` |
| 10 | world position of pelvis, both hands, both feet, both shoulders, both knees | feet z within 0.15 of the foot z, hands between feet and head height, left/right mirror about the body | all bones equal, anything outside a 2.5 m box around the foot |
| 10b | convention check: for shoulders, knees and feet in model space, compute both ways and print the left/right mirror error of each (mirrored pair should have equal height and opposite lateral offset) | conj mirror error small | print the plain result's error as information |

Also print `[bd+0x10]` raw (information only; do not use it).

Rules for the math:

- Assume nothing valid: every index is bounds-checked, every float finite and `|p| < 10` in model space, the parent
  walk is capped at `n` steps, any failure marks that bone FAIL and the rest continue.
- Copy the pose array once per frame as the current probe does (re-read `X`, busy, begin, end afterwards; torn means
  drop the frame). Read the parent table and the map with the safe helpers; the table is up to 400 ints, so copy it
  into a fixed `std::array` or reuse an existing buffer. **No heap allocation in per-frame code.**
- State the coordinate conventions, units and derivation in a comment above the math (short), and name the inputs you
  assume valid.

**Optional skeleton overlay** (a checkbox, default off, selected NPC only): for each bone from the parent table, draw a
line from the bone to its parent in world space using the SDK's `DrawLine3D` (the box ESP already uses it; copy that
call style from `Mods/AimAssist`). A wrong convention shows up at once as limbs pointing the wrong way. Draw only bones
that passed the bounds checks. Cap the number of lines (n at most 400). If this adds more than about 60 lines of code
or any new game call, leave it out and say so.

Edge cases, each must end in a visible message and no crash: no NPC selected; NPC despawned between frames; bone data
or map pointers null; table smaller than `n`; head ID missing from the map; dead or ragdolled NPC (just report what
you read); loading screen or menu (do nothing); recording and dump while the window is closed (existing behaviour).

## 7. Constraints

- Files: `Mods/BoneProbe/` only (plus one commit of notes in the notes repo). No edits to AimAssist, the SDK core, or
  `Glacier` headers.
- No pointers kept across frames; no heap allocation per frame; no writes to game memory; no new hooks.
- No new dependencies. Keep the diff small and readable. Do not refactor pass 1 code you don't need to touch.
- Do not install the DLL.

## 8. Definition of done

1. Builds with no warnings from your code. Say the build output line.
2. `docs/specs/bone-probe-v2.md` in the notes repo, written like `bone-probe.md`: status, branch and commits, DLL path,
   what each line checks, the in-game test script, how to read results, offsets used and which spec row each comes
   from, what it does not prove, biggest risks, and the **self-check** below.
3. **Self-check section** in that file, one line each, yes or no with the line number where it holds: null check on
   every pointer; every loop bounded; no pointers kept across frames; no allocation in per-frame code; every file
   touched within `Mods/BoneProbe/`; no writes to game memory (or each write listed); no game call beyond the
   existing ones (list any addition); `0x10FD0B0` is never called; division by `bucketCount` guarded against zero.
4. A short in-game test script for the user (offline, single-player, Hitman 1 mission): install is **not** yours to do.
   Test on one standing NPC, one seated NPC and one walking NPC; press Dump v2 for each and paste back the
   `[BoneProbe2]` lines; if the skeleton overlay exists, say what a correct one looks like and what a wrong one
   looks like.
5. List of what is untested.

## 9. Report back (in chat)

Eight lines at most: build result, branch and last commit, DLL path, what you added, any deviation from this prompt
and why, the one risk you are least sure about, the path of the notes file. Then commit and push the notes file.

## 10. Stop conditions

Stop and ask the user instead of guessing if: the spec is ambiguous in a way that changes what the probe would print;
a struct field in the SDK headers contradicts the research doc; you would need a new game call or a write to game
memory; the exe PE timestamp the probe prints is not `0x6B128685`; anything would touch online features.

Hard constraints again: read-only, no hooks, no writes, never call `0x10FD0B0`, no install, nothing online, fail
loudly on bad data.
