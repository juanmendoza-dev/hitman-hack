# Bone probe v2 (read-only in-game check of head index, parent table and world position)

Status: **v3 fixes built, not run in-game, not reviewed yet.** v2 (`370b11b1`) lagged badly in game with the window open; this
version fixes the lag and the review findings V1 to V11 (`docs/reviews/bone-probe-v2.md`).

- Mod: `Mods/BoneProbe/` in the SDK clone, branch **`bonememprobe3`** (local only, off `bonememprobe2` `370b11b1`). Commits:
  - `6246767b` page check with `QueryWorkingSetEx` instead of `VirtualQuery` (the lag)
  - `81fb2ff6` v2 computed on demand only, overlay from local copies, timing readout, review fixes V1 to V8, V10, V11
  - `73769189` pages outside the working set fall back to `VirtualQuery` (a trimmed page is not unreadable)
  - `ebfcb510` the overlay and the WARN cap say why the index is untrusted (identity rig: dump another outfit)
- The clone is left on `bonememprobe3`, so the next `build-aim.bat` builds this branch.
- DLL: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\_build\x64-Release\Mods\BoneProbe\BoneProbe.dll` (not installed).
- Build (Git Bash): `PATH="$HOME/.cargo/bin:$PATH" RUSTUP_TOOLCHAIN=nightly cmd //c "C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\build-aim.bat"`.
  Result: `[8/9] Linking CXX shared library Mods\BoneProbe\BoneProbe.dll`, `BUILD OK`, no warnings from BoneProbe.
- Game: HITMAN3.exe **3.300.1.0** only (PE timestamp `0x6B128685`). On another build v2 and the overlay do not run.
- Line numbers below are `BoneProbe.cpp` at `ebfcb510`.

## The lag: cause, fix, numbers

### What dominated (likely; confirmed only by "Time read checks" in game)

**`VirtualQuery` in the read check.** Every checked read called `VirtualQuery` on the target page. Its cost is not
constant: the kernel walks the page tables from that page to the end of the run of identically mapped pages, so it grows
with how much resident memory follows the address. Bench on this machine (`vq.cpp`, a committed and touched region,
query at its first page):

| region | untouched | touched (resident) | query at the last page |
|---|---|---|---|
| 1 MB | 2 us | 4 us | 0.4 us |
| 64 MB | 5 us | **856 us** | 0.4 us |
| 512 MB | 0.6 us | **5.5 ms** | 0.4 us |
| 2 GB | 6 us | **36 ms** | 0.4 us |

Game heaps are large resident arenas, and the bone data, map, nodes and network buffers live in them.

**Reads per frame before (static count, `370b11b1`):**
- pass 1: 19 checked reads
- v2: about 60 to 75 checked reads, every frame while the window was open. The 15 map lookups are 3 to 5 reads each,
  and line 4 checks two whole arrays.
- Total about 80 to 95 `VirtualQuery` calls per frame. Even a few landing early in a large arena cost milliseconds each.

v1 had about 19 calls per frame and no reported lag; v2 put about five times as many on every frame.

**The other suspects are small** (bench):
- The 20 KB view copy: 0.12 us.
- 15 `std::format` lines: 10 us.
- The skeleton math: 11 us per convention for 231 bones (max depth 12).
- The overlay was off by default, so `DrawLine3D` under the lock (V10) was not in play for the reported lag.

**This is a hypothesis backed by a desk bench, not an in-game measurement.** The "Time read checks" button (below)
measures it in game: it times `VirtualQuery` against the new check on 8 live addresses and prints the region size behind
each.

### Fix

1. **Read check** (`IsReadable`, `:201-245`): one `K32QueryWorkingSetEx` call per checked read, for exactly the pages of
   the span (at most 17, stack array). It looks only at those pages, so its cost is flat: 0.34 to 0.4 us on any region
   size.
   - A page it reports as valid (in our working set) must have readable protection, with no guard or no-cache.
   - A page it reports as not valid is out of the working set. That covers guard, no-access, reserved, never-touched and
     OS-trimmed pages (bench: all four of the first kinds read as not valid).
   - Only for those pages, one `VirtualQuery` on that page decides, with v2's rule: committed, readable, no guard or
     no-cache. So the check accepts exactly what v2 accepted and never clears a guard page.
   - The fallback is counted in the readout's `VirtualQuery` column. Pages the game touches every frame are in the
     working set, so expect 0 per frame. A few on a Dump v2 frame (cold map nodes, rig2global, the PE header) are fine.
   - SEH stays around every read as before.
   - `K32QueryWorkingSetEx` is a kernel32 export: no new library.
2. **v2 lines on demand** (`ProcessV2Request`, `:2125`).
   - Lines 1 to 10b are computed once per **Dump v2** press, and once automatically when the selection changes (not
     logged).
   - The text is formatted once, on the game thread, and published with a generation counter. The window copies it only
     when the generation changes (`CopyView`, `:2380`), so no `std::format` runs per frame for v2.
   - A busy or torn frame retries for up to 30 frames, then prints why it gave up.
3. **Overlay** (`UpdateOverlay`, `:2248`).
   - Reuses this frame's pose copy from pass 1 and bulk-copies the parent table (2 pointer reads plus 1 copy,
     `CopyParents`, `:1081`).
   - Marks each entry sane once (`MarkSane`), then does the composition on the local copies only (`SkeletonLines`,
     `:1097`).
   - The endpoints go to fixed arrays (`OverlayFrame`, 400 lines per convention), published under the lock.
   - The render thread copies them out under the lock, then draws unlocked (V10, `OnDraw3D`, `:2676`).
4. **Idle** (`OnFrameUpdate`, `:2020`): an early return and nothing else while all of these hold:
   - the window is closed, collapsed, or hidden with the SDK UI;
   - the overlay is off;
   - no button is pending.

   `OnDrawUI` is not called while the SDK UI is hidden (`ImGuiRenderer.cpp:840`), so the window counts as shown only
   while its heartbeat is less than 250 ms old.
5. **No heap allocation in game-thread or render-thread per-frame code.**
   - The one exception is `m_Candidates`, v1 code: `clear()` keeps its capacity, so it allocates only when the actor
     count grows.
   - The UI thread still formats the pass 1 step text every frame. That is v1 code, left alone, and the timing readout
     measures it.

### Numbers

| per frame | before (`370b11b1`, static count) | after (static count + desk bench) |
|---|---|---|
| checked reads, window open, overlay off | about 80 to 95, each a `VirtualQuery` | 19 (pass 1 only), 0 `VirtualQuery` |
| checked reads, overlay on | same + overlay | 22 (19 pass 1 + 3 parent table) |
| checked reads on a Dump v2 frame | same | about 90, once |
| `VirtualQuery` calls | about 80 to 95 | 0, unless a page is out of the working set (counted); 8 more on a "Time read checks" frame |
| cost of the checks | 0.4 us to 36 ms **each**, by region | about 0.35 us each, about 8 us with the overlay on |
| overlay math | 231 walks + `IsSaneEntry` per ancestor step | about 11 us conj, about 22 us with plain too |
| v2 text | about 40 `std::format` every UI frame | none per frame |
| window closed / collapsed, overlay off | full pass 1 + v2 every frame while shown | early return only |

Estimate, game thread with everything on: about 8 + 22 + `CollectActors` (SDK `QueryInterface` per actor, not
benched). The window build is about 10 to 30 us for the pass 1 text. That should be under the 100 us target, but
**only the in-game readout counts**.

**Deviation:** the brief asked for at most about 10 checked reads per frame for the overlay. It is 22, because pass 1
(19 reads, the vtable checks on actor, entity, network and bone data, plus the torn re-check) runs before the overlay
uses the pose. Each read now costs about 0.35 us, so the 22 cost about 8 us. Merging pass 1 into block reads would mean
rewriting v1 code that has been tested in game, for about 4 us.

### Timing readout (top of the window, and in both dumps)

`cost, avg / max over the last second: game thread A / B us per frame (pass 1 chain, overlay positions), window build,
overlay draw; per game frame: checked reads, page queries, VirtualQuery`.

- The text is reformatted once a second, not every frame.
- The max matters more than the average: a hitch shows there.
- **Time read checks (one hitch)** runs one v2 computation, then times `VirtualQuery` and the new check on: actor,
  morpheme entity, bone data, network X, pose array, parent table, map buckets and map nodes.
- It prints each address, both times and the region size behind the address, in the window and as `[BoneProbe2] read
  check ...` log lines. A row whose page was out of the working set says "VirtualQuery fallback", which explains a slow
  new check there.
- This frame may hitch once: that is the old check being timed.

## Review findings (V1 to V11)

| ID | what changed | where |
|---|---|---|
| V1 | Line 9 text now says **"tilt, scale and z origin only"**; yaw and position are left to 9b and the overlay. **New line 9b** (details below). | `:799-820`, 9b `:1000-1057` |
| V2 | Posture comes from the model-space pelvis z: standing 0.80..1.10 (0.94 seen), seated 0.35..0.75 (a **guess**), anything else UNKNOWN (WARN). Lines 8 and 9 accept only that posture's band, and the raw pelvis z is printed. Line 8 also needs head z > neck z (FAIL) and pelvis-to-head 3D length 0.45..0.85 m in any posture (FAIL), and warns when head-neck is outside 0.03..0.30 m. | `:766-797`, constants `:92-111` |
| V3 | If line 5 or 6 is not PASS, lines 8, 9, 10 and 10b are capped at WARN and say "head index untrusted". 9b is not capped: it compares frames, not bones. | `:975-982` |
| V4 | Line 6 copies `rig2global` (n ints, one read) and round-trips every found ID. It prints matches / found, and how many IDs have `map[id] != id`, each with its chain. FAIL on any mismatch; WARN when no found ID has `map[id] != id` (an identity table would pass) or on inline storage. `[bd+0x100]` is printed as the inferred end. | `:672-710` |
| V5 | 10b is graded only on a **still standing** NPC: speed below 0.2 m/s over 0.3 to 1 s, from a 50 ms position ring (data only). On a **seated** NPC it grades the foot height above the model floor (z = 0), conj against plain: PASS if conj ≤ 0.25 m and plain is worse by ≥ 0.10; FAIL if conj is worse by ≥ 0.10. Anything else WARNs "not graded". Model foot z is printed for both conventions. A "plain convention too (blue)" checkbox draws the plain skeleton. | `:890-973`, `TrackSpeed` |
| V6 | Sticky `m_BoneIdFaulted`: after a fault, Resolve head ID refuses without calling. | `:1968`, `:1996` |
| V7 | Line 3 WARNs unless `parent[i] < i` for every i; the text says so. Later lines accept line 3 at WARN. | `:620-623` |
| V8 | Prints the actor's `m_bWorldTransformDirty` (read through the SDK bitfield in `CollectActors`, no update called) on line 9, and the linked entity's bit (`+0x6C` & `0x80000`) on 9b. | |
| V10 | The overlay copies the endpoints out under the lock, then draws. | `:2684-2694` |
| V11 | Line 5 "other IDs missing" can no longer wrap. | line 5 text |
| colour | The overlay is green only when the last v2 computation for this actor had lines 5, 6 and 9 PASS; otherwise orange (also before any computation). The window says why it is orange, and so does the WARN cap on lines 8 to 10b: line 5 not PASS, line 6 identity-like rig, line 6 not PASS, or line 9 not PASS. | `UntrustReason`, `ProcessV2Request`, `OnDraw3D` |

### Line 9b (V1), how it works

- **Lead:** SDK header `ZHM5BaseCharacter+0xC8 TEntityRef<ZLinkedEntity> m_pGeomLinkedEntityInterface`. So
  `m_entityRef` is at `actor+0xC8` and `m_pInterfaceRef` at `actor+0xD0`.
- **Candidates** (interface pointers may point into the object):
  - `[actor+0xD0]` as given
  - `[actor+0xD0] - 0xD0` (`ZLinkedEntity` has a second vtable subobject at +0xD0)
  - `[actor+0xC8] - 8` (`ZEntityRef::m_pObj` points 8 into the entity, pass 1 step 3)
- **Match** needs both:
  - vtable == base + `0x1F5DB58`, the `ZLinkedEntity` RTTI vtable (`rtti.py` on the hash-checked exe copy, same RVA as
    the research row whose slot `0x358` returns `[rcx+0x238]`);
  - `[obj+0x238] == bd`.

  The line names which candidate matched.
- **Proxy:** a `ZLinkedProxyEntity` vtable (`0x1F61F08`) is reported, not followed. Its getter `0x1234DA0` goes through
  `[this+0x328]` first (checked with `asmat.py`).
- **On a match:**
  - Reads its `m_mTransform` (`+0x20`, 48 bytes) and dirty bit.
  - Prints both matrices, the translation distance, the yaw difference (angle between the horizontal X axes) and the
    largest axis angle.
  - PASS: ≤ 0.05 m and ≤ 2°. FAIL: > 0.25 m or > 10°. WARN in between.
- **No match:** WARN "NOT REACHABLE" with what each candidate held. The overlay is then the only check of yaw and
  position.
- **Cost:** about 45 lines of logic, no game call, every read checked.

## Lines (v3)

| # | line | PASS | WARN | FAIL |
|---|---|---|---|---|
| 1 | `bd`, `n = [bd+0xB0]`, network n; `[bd+0x10]` raw | `n == network n`, 20..400 | | otherwise. Lines 2 to 10b do not run |
| 2 | parent table `[bd+0x78]`/`[bd+0x80]` | readable, aligned, length `>= n`, copied | | null, misaligned, `< n` |
| 3 | parent sanity | as v2, and `parent[i] < i` for all i | not topological | range, cycles, all equal |
| 4 | map header | unchanged | | |
| 5 | 15 rig indices | head found, no duplicates | another ID missing | head missing, duplicates |
| 6 | rig2global round trip, all found IDs | all match, at least one `map[id] != id`, pointer storage | identity-like or inline | any mismatch, array unreadable |
| 7 | head chain reaches the pelvis | unchanged | | |
| 8 | model head, posture, neck, torso | head z in the posture's band, above pelvis and neck, torso 0.45..0.85, head-neck 0.03..0.30 | posture unknown, out of band, neck or pelvis missing, head-neck out of range, index untrusted | head invalid, not above pelvis or neck, torso out of range |
| 9 | world head (tilt, scale, z origin only), dirty bit | dz in the posture's band, horizontal < 0.6, frame match | posture unknown, out of band, horizontal, frame mismatch, index untrusted | dz < 0.3 or > 2.2, not finite |
| 9b | `ZLinkedEntity` matrix vs actor matrix | ≤ 0.05 m and ≤ 2° | not reachable, or between | > 0.25 m or > 10°, not finite |
| 10 | world bones relative to the foot | unchanged | + index untrusted | unchanged |
| 10b | convention | standing + still: conj clearly better on shoulders and knees; seated: feet on the floor with conj, plain clearly worse | not graded (walking, unknown posture), no decision, index untrusted | plain clearly better, conj invalid |

Math, offsets and the 10b mirror error are unchanged from v2 (`bone-head-index-research.md` section 4). Every
composition now reads only local copies (`PoseRef`, `:466-512`), with entry sanity checked once per copy.

**When the copies are refreshed:**
- Pose: every frame while the window is shown or the overlay is on (pass 1).
- Parent table for the overlay: every frame while the overlay is on.
- Parent table, map lookups and rig2global for the lines: once per Dump v2 press or selection change.
- `bd`, `X`, begin and end: re-read and re-checked each time; nothing is kept across frames.

## In-game test script (offline, single-player)

Installing is your call: copy `BoneProbe.dll` into the game's mods folder only when you decide to. Start a
**single-player, offline** Hitman 1 mission (Paris), open the SDK menu, click **BONE PROBE**.

1. **Lag first.**
   - Play for a minute with the Bone probe window open, then a minute with it collapsed. The game should feel normal.
   - Then tick **Skeleton overlay** and **plain convention too (blue)** (everything on), wait 2 s, and paste the top
     line of the window ("cost, avg / max ...").
   - Target: game thread average under 100 us, max under a few hundred. The `VirtualQuery` column should read 0.
2. **Time read checks (one hitch):** press it once near an NPC and paste the `[BoneProbe2] read check` lines.
   - Prediction: v1 ran without lag, so the actor, entity, bone data, network X and pose rows should be fast.
   - If the lag cause is right, at least one of the parent table, map buckets or map nodes rows shows a VirtualQuery in
     milliseconds, with a large "region from this page".
   - If all eight rows are fast, the cause is something else. Then paste the timing line from step 1 (its max column)
     and say whether the game still lags.
3. **Standing NPC:** stand a few metres from an idle NPC that is not walking. Nearest alive picks it. Press **Dump v2**
   and paste the `[BoneProbe2]` lines.
4. **Seated NPC** (a chair or bench, not a bar stool): select it (Next actor), press **Dump v2**, paste.
5. **Walking NPC:** select it and press **Dump v2** while it walks. Paste. 10b should say NOT GRADED.
6. **Overlay:** tick **Skeleton overlay** for each of the three, then also tick **plain convention too (blue)**. Say
   what you see.
   - **Colour:** green means lines 5, 6 and 9 passed for this NPC. Orange: the overlay line under the checkboxes says
     why.
     - "not computed for this actor yet": press Dump v2.
     - "identity-like rig": this NPC's rig cannot confirm its index (expected for some rigs; the research guesses NPC 1's
       is one). Dump NPCs in other outfits until line 6 lists an ID with `map[id] != id`; only those can turn green. The
       shape of the orange figure still counts.
   - **Correct:** the stick figure sits on the body and moves with it:
     - spine up the middle, head at the head;
     - arms into the hands, legs to the feet;
     - facing the way the NPC faces.
   - **Wrong convention:** limbs bent the wrong way, or shins through the chair on the seated NPC. Compare green or
     orange against blue: the one that matches the body is the right convention.
   - **Wrong frame:** a correct-looking figure that is rotated (facing sideways or backwards) or offset from the NPC.
     Line 9b should then FAIL, or say NOT REACHABLE.
   - **Wrong indices or parents:** a tangle of lines, or nothing.
7. Optional: a dead NPC (Next actor). Paste what it prints.
8. If the window says "FAULT in GetBoneID", quit the game. If the game crashes, say what you pressed last and send the
   newest `ZHMModLoader.log`.

**Reading 9b:** PASS means the actor matrix is the bone frame (same as the `ZLinkedEntity`), so head-aim can use it.
FAIL means it is not: the `ZLinkedEntity` matrix must be used. NOT REACHABLE means only the overlay tells.

## Self-check

| item | answer | where |
|---|---|---|
| null check on every pointer | yes. Every game read goes through `ReadValue`/`CopyBytes` → `IsReadable`, which refuses 0 and any page that is not resident and readable. The 9b candidates are skipped at 0. All v2, overlay and 9b reads run under SEH | `:204`, `:1019`, `:1061-1077`, `:1081-1093` |
| every loop bounded | yes. Page check ≤ 17 pages (`:212`, `:224`), map chain ≤ 64 (`:528`), cycle walk ≤ n (`:610`), head chain ≤ n (`:728`), bone walk ≤ n (`:501`), 15 IDs (`:653`, `:693`), 3 candidates (`:1016`), skeleton ≤ n−1 twice (`SkeletonLines`), overlay copy and draw ≤ 400 (`:2689-2690`), speed ring 16 (`:2181`) | as listed |
| no pointers kept across frames | yes. `m_Work = {}` every frame (`:2064`), and `bd`, the parent table and the map are re-read for each computation. The overlay, the speed ring and the v2 text hold positions and numbers only | |
| no allocation in per-frame code | game and render thread: yes, fixed `std::array` buffers (`OverlayFrame`, `PoseRef` arrays). The exception is `m_Candidates` growth (v1). The UI thread formats the v1 pass 1 text each frame (unchanged), and the v2 and timing text only on change | |
| every file touched within `Mods/BoneProbe/` | yes. `git diff --stat bonememprobe2..bonememprobe3`: `BoneProbe.cpp`, `BoneProbe.h` | |
| no writes to game memory | yes. `CopyBytes` writes only into the probe's own arrays | |
| no game call beyond the existing ones | yes. New calls are Windows APIs on our own process (`K32QueryWorkingSetEx`, `QueryPerformanceCounter`; `VirtualQuery` only on the button), plus SDK `IRenderer::DrawLine3D` as before | `:218`, `:238`, `:2330` |
| `0x10FD0B0` never called | yes. It appears only in a comment | `:514` |
| division by `bucketCount` guarded | yes. Line 4 requires `>= 1`, and `LookUpRigIndex` checks `== 0` again | `:632`, `:517` |

## Edge cases (each ends in a visible message, no crash path found)

| case | what you see |
|---|---|
| no NPC selected | "no actor selected"; v2 "v2 not run: no actor selected"; overlay note "no actor selected", nothing drawn |
| NPC despawns between frames | the selection falls back to the nearest alive NPC, and the new selection triggers a v2 computation. The overlay drops lines from another actor or older than 250 ms |
| `bd`, map or parent table null | line 1, 2 or 4 FAIL (BAD READ); overlay note "parent table unreadable" |
| parent table shorter than n | line 2 FAIL; overlay nothing drawn |
| head ID missing from the map | line 5 FAIL, lines 6 to 9 not run ("needs ..."); overlay orange |
| dead or ragdolled NPC | Next actor reaches it. Posture prints UNKNOWN when the pelvis is outside both bands, and the lines say what they read |
| loading screen or menu | the frame callback is play-mode only; with no actor manager the window says so |
| window closed or collapsed | early return; with the overlay on, only selection, pass 1 and the overlay run |
| busy or torn frames | v2 retries up to 30 frames, then prints why; the overlay keeps its last lines for 250 ms |

## Deviations and choices

- **Checked reads for the overlay: 22, not about 10** (see Numbers).
- **Time read checks** is a button rather than a legacy-mode toggle: one frame of real before/after numbers without
  keeping the slow path in the probe.
- **Pass 1 still runs every frame while the window is shown** (the steps are live, as in v1). Its text is still
  formatted per UI frame (v1 code, measured by the readout).
- **The seated posture band and the seated 10b thresholds are guesses.** The raw pelvis z and foot z are printed so the
  first seated dump can set them.
- **Posture assumes the model origin is on the floor** (the actor foot). That holds standing (0.94 m pelvis); it is
  unverified seated.
- **The 9b thresholds** (0.05 m, 2°) assume the two matrices are the same frame updated in the same frame. A dirty bit
  set on either can add one frame of motion on a walking NPC: grade 9b on a still NPC.
- **Commits:** `81fb2ff6` is one large commit (about 1,250 lines). The restructure and the review fixes share the same
  functions, and splitting them without interactive staging was not worth it. Every later fix is its own commit.

## Untested

- Everything in game: nothing of v3 has run. The build compiles; the static_asserts on the hash and the two rotations
  pass at compile time.
- The lag cause in game (the desk bench and the static read count only). The readout and Time read checks will show it.
- 9b: whether `[actor+0xD0]` is the `ZLinkedEntity`, which candidate matches, and whether the matrices agree.
- The seated posture band and the seated 10b grading.
- The speed estimate (no actor has moved under it yet).
- The overlay drawing, the green/orange colour and the blue plain skeleton: never seen on screen.
- How often a page the probe needs is out of the working set in game (the `VirtualQuery` column of the readout). The
  fallback keeps it correct either way; a high count per frame would bring back part of the old cost.
- Behaviour on a wrong-build exe.

## What this does not prove

- Anything for rigs other than the three tested NPCs, or for ragdolls.
- That the network pose buffer is a consistent snapshot (the torn check is a lower bound).
- The bone orientation (only positions are composed).
