# Bone probe v2 (read-only in-game check of head index, parent table and world position)

Status: **built, not run in-game, not reviewed yet.**

- Mod: `Mods/BoneProbe/` in the SDK clone, branch `bonememprobe2` (local only, off `bonememprobe` `292cfced`).
  Commits:
  - `c07162ce` GetBoneID fault message (review B1, B2)
  - `4cdba360` keep the whole actor matrix with the selection
  - `f43545cd` v2 lines, Dump v2, skeleton overlay
  - `370b11b1` 10b grades conj against plain, line 9 compares model and world head
- The clone is left on `bonememprobe2`, so the next `build-aim.bat` builds this branch.
- DLL: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\_build\x64-Release\Mods\BoneProbe\BoneProbe.dll` (not installed).
- Build (Git Bash): `PATH="$HOME/.cargo/bin:$PATH" RUSTUP_TOOLCHAIN=nightly cmd //c "C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\build-aim.bat"`.
  Result: `[8/9] Linking CXX shared library Mods\BoneProbe\BoneProbe.dll`, `BUILD OK`, no warnings from BoneProbe.
- Game: HITMAN3.exe **3.300.1.0** only. If the exe PE timestamp is not `0x6B128685`, v2 does not run and the first
  v2 line says WRONG BUILD in red.

v2 tests the static findings of `bone-head-index-research.md` (pass 2). Pass 1 steps 1 to 8 are unchanged, and v2
runs only on frames where all eight PASS and the frame is not busy or torn.

## What it checks

A new "Probe v2" section in the Bone probe window, under the pass 1 steps. It shows one line per check (PASS green,
WARN yellow, FAIL red, FAULT magenta, not run grey), recomputed every good frame for the selected NPC.
**Dump v2** writes the same lines to the log with the prefix `[BoneProbe2]`.

| # | line | PASS | WARN | FAIL |
|---|---|---|---|---|
| 1 | `bd`, `n = [bd+0xB0]`, network n; `[bd+0x10]` raw (information only) | `n == network n`, 20..400 | | otherwise. Lines 2 to 10b do not run |
| 2 | parent table `[bd+0x78]`, `[bd+0x80]`, length, and whether it is `== n` / `n+1` | readable, aligned, length `>= n`, first n ints copied | | null, misaligned, `< n`, copy failed |
| 3 | `parent[0]`; for i > 0: count `< i`, count `<= 0`, count outside `[-1, n)`, cycles (walk capped at n); raw `parent[1..12]` | `parent[0]` is -1 or 0, nothing out of range, no cycles, not all equal | | otherwise |
| 4 | map header at `bd+0x128`: count, bucket count, buckets, nodes | count 1..4096, buckets 1..65536, bucket array and `count` nodes readable | | otherwise |
| 5 | rig index for head 7, pelvis 1, neck 5, l/r foot 13/21, l/r hand 33/58, l/r upperarm 25/50, l/r forearm 29/54, l/r thigh 8/16, l/r calf 12/20 | head found in `1..n-1`, no duplicates | some other ID missing | head missing or out of range, duplicates |
| 6 | `rig2global[headIdx]` (inline bit 62 of `[bd+0x108]`, data `[bd+0xF8]`) | `== 7` and pointer storage | `== 7` but inline storage (implausible) | anything else: then trust neither the map nor this array |
| 7 | head parent chain up to the root (first 32 indices printed) | reaches the pelvis index | | broken (parent `>= n`, walk `> n`) or never reaches the pelvis |
| 8 | model head with the conjugate recipe; pelvis; plain `rotate(q, v)` as information | head z in 0.9..1.8 and above the pelvis | z outside 0.9..1.8, or no pelvis to compare | invalid math, or head at or below the pelvis |
| 9 | world head with the actor `m_mTransform`; `head.z - foot.z`; horizontal distance to the foot; the same two numbers in model space; axis lengths | dz in 1.55..1.75 (standing) or 1.1..1.3 (seated), horizontal `< 0.6`, world and model numbers within 0.05 | dz outside both bands; horizontal `>= 0.6`; FRAME MISMATCH (world and model numbers differ by more than 0.05) | dz `< 0.3` or `> 2.2`, matrix not finite |
| 10 | world pelvis, both hands, feet, shoulders (upperarm), knees (calf), each printed minus the foot | every bone placed, inside a 2.5 m box around the foot, feet within 0.15 m of foot z, hands between the lowest foot and the head | a foot or hand outside its height range | a bone has no index, bad math, is outside the box, or all bones are within 1 cm of each other |
| 10b | mirror error for shoulders, knees and feet in model space, conj and plain; per pair `plain - conj`; sums over shoulders and knees | each conj error `<= 0.10` **and** plain sum - conj sum `>= 0.03` (conj clearly better) | otherwise; the line then says "does not decide the convention, use the overlay" | a conj error `> 0.25`, conj invalid, or conj sum - plain sum `>= 0.03` (plain clearly better). Feet are information |

Mirror error (10b) = `|L.z - R.z| + | |L.xy - P.xy| - |R.xy - P.xy| |`, P = pelvis, all in model space with one
convention for the whole walk. Conj and plain differ by only 9 to 13 degrees at the pelvis, which moves this error by a
few centimetres. A small conj error alone could therefore pass with the wrong convention too, so 10b grades the
**difference** between the two. It needs no lateral axis (unknown in model space): a mirrored pair has equal height and
equal horizontal distance from the pelvis. Shoulders use the upperarm bone and knees the calf bone (pass 1 table:
"l_upperarm / r_upperarm (shoulders)", "l_calf / r_calf (knees)").

Lines that cannot run say which earlier line they need. If v2 does not run at all, the section says why: no actor
selected, no good frame yet, wrong build, or pass 1 not all PASS.

**Skeleton overlay** (checkbox, default off): a green line from each bone to its parent, in world space, using the
conjugate recipe and the actor matrix. Only for the selected NPC. Bones whose math failed, and lines to the root (bone
0), are not drawn. Nothing is drawn if the last good result is older than 250 ms (NPC gone, chain failing) or the window
is closed. It uses the SDK's `DrawLine3D` like the box ESP, and it shows only while the SDK UI is visible.

## Math (as coded, `BoneProbe.cpp:322-415`)

```
Rot(q, v) = v + q.w*c + cross(c, q.xyz), c = 2*cross(v, q.xyz)      // = rotate(conj(q), v), as the game does it
p = pose[i].pos; for each parent a (stop at parent <= 0): p = Rot(pose[a].rot, p) + pose[a].pos
world = p.x*W.XAxis + p.y*W.YAxis + p.z*W.ZAxis + W.Trans           // row vectors
```

- W is the SDK's `ZSpatialEntity::m_mTransform`, an `SMatrix43` at `+0x20` (`ZSpatialEntity.h:59`, static_assert
  at `:91`), with fields `XAxis +0x0`, `YAxis +0xC`, `ZAxis +0x18`, `Trans +0x24` (`ZMath.h:194-197`).
- It is read from `QueryInterface<ZSpatialEntity>()` on the actor's entity ref: the same read that already gave the
  foot position, now copied whole instead of only `Trans`.
- This matches the research layout (`X +0x20, Y +0x2C, Z +0x38, Trans +0x44`), so there is no contradiction.
- Compile-time checks:
  - `Fnv1a32` matches the five constants the game inlines (7, 4, 5, 13, 21).
  - Plain rotation of x by 90 degrees about z gives +y and the conjugate gives -y. This catches a swapped cross
    product.
- Every bone used is checked first: finite, |q| within 1 ± 0.05, parent in range, walk at most n steps, result finite
  and `< 10 m` in model space.

## In-game test script

1. Installing is the user's call. Copy `BoneProbe.dll` into the game's mods folder only when you decide to, and enable it
   in the SDK mod menu.
2. Start a **single-player, offline** Hitman 1 mission (e.g. Paris). Open the SDK menu, click **BONE PROBE**.
3. **Standing NPC:** stand a few metres from an idle NPC. "Nearest alive" picks the nearest one. Check the line 1 to
   10b colours, press **Dump v2**, and paste the `[BoneProbe2]` lines.
4. **Seated NPC:** walk to a seated NPC (bar, chairs), select it (Nearest alive or Next actor), and press **Dump v2**.
5. **Walking NPC:** select a walking NPC and press **Dump v2** while it walks.
6. Tick **Skeleton overlay** for each of the three and say what you see.
   - **Correct:** a green stick figure on the NPC's body. Spine up the middle, head at the head, arms into the hands,
     legs down to the feet, moving with the animation.
   - **Wrong convention:** limbs bent the wrong way, arms or legs through the body or pointing off to the side,
     a mirror-image pose.
   - **Wrong root frame:** a correct-looking figure that is rotated (lying flat, facing sideways), or offset from the
     NPC.
   - **Wrong indices or parents:** a tangle of lines, or nothing.
7. Optional: a dead NPC (Next actor reaches it). Just paste what it prints.
8. If the window ever says **"FAULT in GetBoneID ... QUIT THE GAME NOW"** (pass 1 Resolve head ID button), quit the
   game. If the game crashes, say what you pressed last and send the newest `ZHMModLoader.log`.

## How to read the results

- **All PASS on the three NPCs, overlay on the body:** the offsets, the head lookup, the conjugate recipe and the actor
  matrix are right. The head feature can be built from this.
- **Line 6 FAIL:** the map and `rig2global` disagree. Trust neither.
- **Line 9: compare the world numbers with the model numbers on the same line.**
  - If they match (no FRAME MISMATCH), the actor matrix is upright and unscaled. A large horizontal distance is then
    the pose, e.g. a seated NPC leaning forward, not a wrong frame.
  - If they differ, the matrix tilts or scales the model. Also look at the axis lengths: they should all be 1.000.
  - A matching but wrong frame is still possible: e.g. the NPC faces one way and the skeleton another. Only the
    overlay shows that. If the overlay sits off the body, the actor `m_mTransform` is not the bone root frame, and
    the `ZLinkedEntity` path from the research's section 7 is needed.
- **The convention is decided by 10b's comparison and by the overlay on the seated NPC.** With the knees bent about
  90 degrees, the wrong convention bends the shins the wrong way.
  - 10b "conj clearly better" supports the research.
  - "PLAIN CLEARLY BETTER" means the conjugate reading is wrong.
  - "does not decide" means: trust the overlay.
  - Report both rows either way.
- **Line 9 WARN between bands:** probably a crouch or a lean. Note the pose.
- **Line 2 says `== n` or `n+1`:** information for the research. Either passes.

## Offsets used (constants block at the top of `BoneProbe.cpp:52-122`)

| constant | value | row in `bone-head-index-research.md` section 2 |
|---|---|---|
| `[bd+0x10]` (print only) | `0x10` | section 5, "Also print `[bd+0x10]`" |
| parent begin / end | `bd+0x78` / `bd+0x80` | "parent table begin / end" |
| parent walk stop | `parent <= 0` | "parent walk stop" |
| map | `bd+0x128` | "global→rig map" |
| map count / bucket count / buckets / nodes | `+0x00` / `+0x08` / `+0x10` / `+0x18` | "map: element count", "map: bucket count", "map: buckets", "map: nodes" |
| node layout | 12 bytes `{next, key +4, value +8}`, empty `0xFFFFFFFF` | "map: nodes", "map: buckets" |
| hash | FNV-1a 32, `% bucketCount` | "map hash" |
| rig2global data / flags | `bd+0xF8` / `bd+0x108` bit 62 | "rig→global array" |
| bone count | `bd+0xB0` (pass 1 constant, reused) | "bone count" |
| world frame | actor `ZSpatialEntity::m_mTransform` | "world frame for bones" (inferred equal to the `ZLinkedEntity` one) |
| expected PE timestamp | `0x6B128685` | task brief |

## Self-check

| item | answer | where |
|---|---|---|
| null check on every pointer | yes. Every game read goes through `ReadValue`/`CopyBytes`/`IsReadable`, which refuse 0 and unmapped memory. The parent begin is also checked `!= 0`. The v2 code is inside `__try` | `BoneProbe.cpp:140`, `:166`, `:177`, `:482-485`, `:800-817` |
| every loop bounded | yes. Parent copy n ≤ 400 (`:488`), sanity loop and cycle walk ≤ n each (`:497`, `:508`), hash chain ≤ 64 steps and node index ≤ 65536 (`:431`), bone walk ≤ n (`:404`), head chain ≤ n (`:602`), 15 lookups (`:549`), skeleton ≤ n (`:789`), overlay ≤ n (`:1822`) | as listed |
| no pointers kept across frames | yes. `m_Work = {}` every frame (`:1550`), and bd, the table and the map are re-read every frame. The view holds addresses only as numbers to print. The actor matrix is copied by value (`BoneProbe.h:183`, `:244`) | |
| no allocation in per-frame code | **game thread: yes.** v2 uses fixed arrays inside `ChainResult` (`BoneProbe.h:82` etc.) and the existing `m_Work` member. **Render thread: no.** The window and Dump v2 build `std::string`/`std::vector` text every drawn frame, as pass 1 already does | |
| every file touched within `Mods/BoneProbe/` | yes. `BoneProbe.cpp`, `BoneProbe.h` only | `git diff --stat bonememprobe..bonememprobe2` |
| no writes to game memory | yes, none. `CopyBytes` writes only into the probe's own arrays | |
| no game call beyond the existing ones | yes. No new game function calls. Added only: the `OnDraw3D` plugin callback and `IRenderer::DrawLine3D` (SDK renderer, not game code), and a 48-byte copy of the actor `m_mTransform` from the existing `QueryInterface<ZSpatialEntity>` result instead of 12 bytes | `:1321`, `:1807-1828` |
| `0x10FD0B0` never called | yes. It appears only in a comment. The lookup is re-implemented with checked reads | `:417-459` |
| division by `bucketCount` guarded against zero | yes. Line 4 requires `bucketCount >= 1` before line 5 runs, and `LookUpRigIndex` checks `== 0` again before `%` | `:420`, `:426` |

## Deviations and choices

- **Bands:** WARN is used for "in neither band but not absurd" on lines 8 and 9. The probe cannot tell standing from
  seated, so it passes either band.
- **Line 9 horizontal `>= 0.6` is WARN, not FAIL.** The spec lists it only under PASS, and a seated or leaning NPC can
  have it legitimately. The model-versus-world comparison on the same line tells pose from frame.
- **10b compares the two conventions** instead of grading the conj error alone (see above).
- **Line 6 inline storage** is WARN even if the value is 7: n ints stored inside `bd` is not plausible.
- **Line 10 "left/right mirror about the body"** is covered by 10b. Line 10 itself does not know the body's lateral
  axis in world space.
- **10b grades shoulders and knees only.** Feet are printed: a walking NPC lifts one.
- **The skeleton is drawn with the conjugate recipe only.** The plain recipe appears only in lines 8 and 10b.
- **One large commit** (`f43545cd`) holds all of v2, Dump v2 and the overlay. They are interleaved in one file, and
  splitting without interactive staging was not worth it.
- The diff is larger than "small": about 910 added lines in the cpp. Most of it is per-line text formatting.
  The checks themselves are about 450 lines (`:322-817`).
- Review fixes: B1 (fault message plus `Logger::Error`) and B2 (no second call after a fault). B4 is covered for v2 by
  the timestamp gate, but the GetBoneID button itself is unchanged. B3, B5, B6 and B7 are not touched.

## What this does not prove

- Anything for NPCs on other rigs than the three tested, or for ragdolls (the research's Q5 was not reached).
- That the network pose buffer is a consistent snapshot. The torn check is a lower bound (review B6).
- That the actor matrix is always up to date. The game checks a dirty bit (`m_bWorldTransformDirty`) before using the
  `ZLinkedEntity` matrix, and the probe does not. A one-frame lag while walking would show as a small horizontal
  offset on line 9.
- The bone orientation (only positions are composed).

## Biggest risks

- **The root frame.** If the actor `m_mTransform` is not the frame the bones hang from, every world line is off.
  Line 9 and the overlay show it at once.
- **The quaternion convention.** It comes from emulating the game's code, never from a run. Line 10b and the overlay
  are the in-game check.
- **The map layout.** It was read from one function. A wrong node stride gives BAD CHAIN or a wrong index, which line 6
  catches.

## Untested

- Everything above: nothing has run in-game. The build compiles, and the static_asserts on the hash and the two
  rotations pass at compile time. No unit test ran on the composition against the logged poses.
- The overlay drawing: it has never been seen on screen.
- Behaviour on a wrong-build exe (the timestamp gate is untested).
