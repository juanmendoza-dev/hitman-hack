# You are Agent 2 (reviewer): bone probe v2

Opus 5.5, extra-high effort. You review one diff. You do **not** write or edit feature code. Your only output is a
findings file. You start with no memory of this project; everything you need is here or in the repo.

## Stakes

This is an injected DLL in a running game. A bad read crashes the game. A probe that reports a false PASS is almost as
bad: the user will approve building the head-aim and the skeleton ESP on data that is wrong. Your job is to **try to
break the code and to try to make it lie**, not to confirm it works. Do not trust Agent 1's report
(`docs/specs/bone-probe-v2.md`); read the code yourself.

Keep it cheap: **about 70 tool calls at most.** Stay inside the scope below. Do not review the aimbot, the ESP, the
SDK or style.

## Project context

HITMAN World of Assassination single-player cheat / aim-assist mod, internal DLL on ZHMModSDK. The user does not write
C++; agents do. The bone probe is a **read-only** in-game check. v1 (reviewed, tested in-game) proved the chain from
actor to each NPC's live bone array. v2 adds: the head-index lookup through a per-rig hash map, the parent table, model
and world head position, a mirror check, a Dump v2 button and an optional skeleton overlay. Its numbers come from
static analysis only and have never run in-game.

### Ground rules (verbatim)

1. **Offline / single-player only.** Never touch online features: Elusive Targets, leaderboards, server-side
   progression, anything that talks to the game's servers. Don't help build, ship or share anything that works online.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. **Never install into the game folder** unless the user says so. Build output stays in the build folder until the
   user asks for an install.
4. Never push to the upstream ZHMModSDK remote. It is someone else's repo.
5. If a request would cross rule 1, say so plainly and propose an offline alternative.

## Environment

- SDK clone: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`, branch `bonememprobe2`.
- **Diff to review: `292cfced..370b11b1`** (4 commits: `c07162ce`, `4cdba360`, `f43545cd`, `370b11b1`). Files:
  `Mods/BoneProbe/Src/BoneProbe.cpp` (+919) and `Mods/BoneProbe/Src/BoneProbe.h` (+125). Nothing else should change;
  report it if anything does.
- Game: `HITMAN3.exe` 3.300.1.0, SHA-256 `2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F`. A copy for
  static checks: `C:\Users\superCookie\projects\hitman-aim\re-work\HITMAN3.exe` (scripts `re-work\scripts\`,
  `re-work\scripts2\`, disassembly `re-work\text.asm`). REA with Ghidra may be unavailable (it ran out of memory
  before); `objdump` and Python work.
- Do not build, install or run the game. Read-only review. The previous review is `docs/reviews/bone-probe.md` for
  style and for findings B1 and B2 that this diff claims to fix (B3 to B7 are known and out of scope).

## The spec to review against

`docs/specs/bone-head-index-research.md` (pass 2) is the source of truth: layout table (section 2), head index
procedure (3), composition recipe (4), probe v2 line list (5). The probe spec is `docs/specs/bone-probe-v2.md`.

**Verified in-game before this diff:** the pass 1 chain (actor to bone array, per NPC, live, 231 bones, 0 torn
frames), `GetBoneID("head")` = 7.
**Not verified in-game, static only:** parent table at `bd+0x78/+0x80`; hash map at `bd+0x128` (layout: `u32 count`
+0x00, `u32 bucketCount` +0x08, `u32* buckets` +0x10 with `0xFFFFFFFF` = empty, nodes +0x18 of 12 bytes
`{u32 next; i32 key; i32 value}`, FNV-1a 32 over the 4 key bytes, `bucket = hash % bucketCount`); rig-to-global array at
`bd+0xF8` (inline if bit 62 of the u64 at `bd+0x108`); the conjugate quaternion rule; the actor `m_mTransform` as the
world frame.

## Review these risks, in this order

1. **New pointer reads.** The map header, buckets, node chain (`next` index, `nodes + 12*i`), the parent table copy
   and the rig-to-global array. Check each goes through the checked helpers (`ReadValue`, `CopyBytes`, SEH): null
   `bucketCount` (divide by zero), `i` large enough to overflow or leave readable memory, chain cycles (the step cap),
   `count`, `nb` and size caps, `(end - begin)` arithmetic and signedness, a table shorter than `n`, inline versus
   pointer data (bit 62), reading `index >= n` from `rig2global`. A stale `bd` or map after the NPC unloads: is
   everything re-read each frame, nothing cached across frames?
2. **False PASS (the most important one).** For every check line, ask: could this print PASS on wrong data? Look at
   the ranges (head height 1.4 to 1.8 standing, seated ranges), whether "standing" versus "seated" is decided by data
   or by hope, NaN handling (comparisons with NaN are false, so `!(x < lim)` versus `x >= lim` matters), the
   "all distinct" check, line 6 (`rig2global[head] == 7`), line 7 (chain reaches pelvis), line 9 (world head, actor
   transform), line 10 (limb positions), line 10b (conj beats plain: is the comparison direction right, and is a tie
   or a tiny difference handled?). Say which PASS lines are weak evidence.
3. **Math against the recipe.** Compare the quaternion rotation, the parent walk (stop at `parent <= 0`, cap at `n`
   steps, `par >= n` guard) and the world transform (row-vector: `x*XAxis + y*YAxis + z*ZAxis + Trans`) with section 4
   of the pass 2 doc. Check the SDK matrix type and axis names in `Glacier\*.h` (`ZSpatialEntity`, `SMatrix`,
   `SMatrix43`). The conjugate rule: `Rot(q, v) = v + q.w*c + cross(c, q.xyz)` with `c = 2*cross(v, q.xyz)`. Verify by
   hand on one example. Check the order of arguments in `cross`.
4. **Threading and per-frame cost.** Which thread runs what. The skeleton overlay calls `DrawLine3D` (from a render or
   UI callback?) while the pose copy and the selected-actor data are produced on the game thread: any data race on the
   shared view struct (a lock, an atomic, a copy)? Heap allocation in per-frame code (`std::string`, `std::vector`,
   `std::format` every frame even when the window is closed or the v2 section is collapsed). Work done when nothing
   is shown. The overlay's line cap and its use of bones that failed their checks.
5. **Build gate and calls.** The PE timestamp check (`0x6B128685`): is it done before any v2 read, and does it read the
   header safely? Confirm no new game calls beyond the v1 set, that `0x10FD0B0` is never called, no writes to game
   memory and no hooks (list any you find). Confirm the B1 fix (fault in `GetBoneID` says the lock may be held and
   the junk call is skipped) is correct.
6. **Ground rules.** Anything that could touch online features or install files.

Out of scope: UI layout, naming, comment wording, the aimbot and ESP, pass 1 code that this diff does not change.

## Constraints

- Edit nothing except your findings file. No network use, no new dependencies.

## Definition of done

Write `docs/reviews/bone-probe-v2.md` with:

- **Verdict** on the first line: `OK`, `FIX THEN OK`, or `DO NOT INSTALL`, plus one sentence why.
- **Safe to install for the in-game test as-is?** Yes or no, with any conditions.
- **Findings table:** ID (V1, V2, ...), severity (Critical, High, Medium, Low), file and line, the failure scenario
  (concrete input or state, then what goes wrong), suggested fix in one or two lines.
- **Weak-evidence list:** each PASS line that could pass on wrong data, with what would make it stronger.
- A short list of what you checked and found fine.

Commit and push the file to the notes repo (`C:\Users\superCookie\Desktop\hitman hacks`, branch `main`). Small human
commit message, no AI attribution, never force-push. Do not push the SDK clone anywhere.

## Report back (in chat)

Five lines at most: verdict, safe-to-install yes or no, finding counts by severity, the single most important finding,
the path of the findings file.

## Stop conditions

Stop and ask the user instead of guessing if: you find anything that would touch online features; you cannot tell
whether an offset is right and it decides the verdict; the diff contains files outside the two listed.

Hard constraints again: read-only review, about 70 tool calls, try to break it and try to make it lie, trust the code
and not the report, nothing online.
