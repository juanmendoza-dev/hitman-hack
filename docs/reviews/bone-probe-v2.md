**Verdict: FIX THEN OK.** The probe can't crash the game from what I read: every new read is checked and under SEH, and there are no new game calls, writes or hooks. But lines 8 and 9 can PASS on a wrong bone or a wrong frame, so a green v2 does not yet justify building head-aim.

# Bone probe v2 review (Agent 2)

Diff `292cfced..370b11b1` on `bonememprobe2` (`c07162ce`, `4cdba360`, `f43545cd`, `370b11b1`), SDK clone
`C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`.
- Only `Mods/BoneProbe/Src/BoneProbe.cpp` and `BoneProbe.h` change.
- I read the code myself and did not rely on `docs/specs/bone-probe-v2.md`.
- Nothing was built or run.
- Line numbers are from `BoneProbe.cpp` at `370b11b1`.

## Safe to install for the in-game test as-is?

**Yes**, as a data-gathering test, with these conditions:

- **Line 8 and line 9 PASS do not mean "the head is right".**
  - Use the skeleton overlay on a standing NPC and on a seated NPC to confirm the head and the facing direction (V1, V2).
  - Check line 6 too: if line 6 is not PASS, ignore lines 8 to 10b (V3).
- **Grade line 10b only on a still, standing NPC** (V5).
  - There, a FAIL with "plain clearly better" is real evidence against conj. Do not dismiss it.
  - On walking NPCs, ignore 10b.
  - Also check the convention with the overlay on a seated NPC (bent knees).
- **If the window shows a GetBoneID fault, quit the game.** Do not press "Resolve head ID" again (V6).

## Findings

| ID | Sev | Where | Failure scenario | Suggested fix |
|---|---|---|---|---|
| V1 | High | `:648-662` (line 9), `:683-688` (line 10), text `:1117-1118` | **Lines 9 and 10 cannot see a wrong yaw or a wrong translation in the actor matrix W.** Every world check compares `world - W.Trans`, and uses only the z and the horizontal length. Both survive any rotation about z. The translation cancels out. **Scenario:** the actor `m_mTransform` is yawed 90° or 180° against the `ZLinkedEntity` frame the game really uses, or offset from it (the research's "biggest gap", section 7). Lines 9 and 10 still PASS. The text even says "match (any horizontal offset is the pose, not the frame)". Head-aim would then miss by about twice the head's horizontal offset from the model origin, or by the whole offset. With W upright and unscaled, line 9 is the same number as line 8 (`HeadDz == HeadConj.z`). It adds evidence only about tilt, scale and the z origin. | Reword line 9: "tilt/scale only. Yaw and position: use the overlay". Make the overlay a named manual step in the test plan. For a real check, compare W with an independent frame: read the `ZLinkedEntity`'s `m_mTransform` (pass 1 lead `ZHM5BaseCharacter+0xC8`, checked reads) and print the angle and distance between the two matrices. |
| V2 | High | `:76`, `:638-643` (line 8), `:657-658` (line 9) | **Standing or seated is decided by hope.** Line 8 accepts 0.9 to 1.8 (both postures merged). Line 9 accepts the standing band **or** the seated band, whichever fits. **Scenario:** the map returns a spine or chest bone for ID 7 on a standing NPC. Its z is about 1.2 to 1.3 m. Line 8 PASS, line 9 PASS ("seated" band), lines 10 and 10b unaffected. A neck bone on a tall NPC (about 1.5 to 1.6 m) can also land in the standing band. | Classify the posture from data: model-space pelvis z, already computed at `:636`. The research gives 0.94 standing. The seated value (about 0.5?) is a guess: confirm it in-game first. Print the posture and accept only that band. Also require head z > neck z (the neck index is already looked up). |
| V3 | Medium | `:624`, `:584` | **Upstream FAILs do not gate later PASSes.** `RunV2Positions` runs when line 5 *ran*, not when it passed, and line 6 gates nothing. **Scenario:** line 5 FAIL (duplicate indices), or line 6 FAIL (`rig2global[head] != 7`; the spec says "then trust neither"), yet lines 8 to 10b show green PASS on the same untrusted index. | When line 5 or line 6 is not PASS, cap lines 8 to 10b at WARN and add "head index untrusted" to their text. |
| V4 | Medium | `:566-584` (line 6) | **Line 6 checks only the head, and it is weak when the index is 7.** The spec's own guess is that NPC 1's rig has `map[7] == 7`. Then any identity-like table at `bd+0xF8` gives `rig2global[7] == 7` and PASSes. The pelvis (used by lines 7, 8 and 10b), the hands and the feet are never cross-checked. | Round-trip all 15 found IDs: `rig2global[map[id]] == id`. They are all already checked `< n`, the same guard the head read relies on. Print how many match, and which looked-up IDs have `map[id] != id`. The round trip only tells you something for those IDs. |
| V5 | Medium | `:733-784` (line 10b) | **10b's result can come from the pose, not the convention.** On a walking NPC the left/right asymmetry, mostly the knees, can be larger than the 0.03 m gap that decides. Then a PASS or a FAIL there says more about the stride than about conj or plain. Also, if the two conventions differ only by a yaw at the shared ancestors (pelvis, spine), `|dz| + |dr|` cannot see the difference, and 10b stays WARN. On a still, standing NPC it may well decide. | Add a discriminator that a bent joint inverts. On a seated NPC (knee about 90°), compute the foot z with plain rotation too: conj should put the feet near the floor, plain far from it. Optionally draw a second overlay colour with plain rotation. Only grade 10b on NPCs where pelvis z says standing (V2). |
| V6 | Low | `:1489-1522` | B1/B2 are fixed as described: after a fault the status says the lock may be held, logs it, and the junk call is skipped. But nothing is latched: pressing "Resolve head ID" again calls GetBoneID again, re-entering a function that just faulted with its critical section possibly still owned. The CS is recursive, so the game thread goes on, but the owned count grows and the next fault is just as likely. | Keep a sticky `m_BoneIdFaulted` flag and refuse further calls once it is set. |
| V7 | Low | `:497-519` (line 3) | `parent[i] < i` for all i (topological order) is printed but not graded. A wrong table at `bd+0x78` holding small values with no cycles (for example another int array) passes line 3. | WARN unless `BelowSelf == n-1`. |
| V8 | Low | `:1305-1321` | The transform is copied raw from `ZSpatialEntity::m_mTransform`. The SDK's `GetObjectToWorldMatrix` and the game (`0x10FDA21`) first recompute it when `m_bWorldTransformDirty` is set. On a moving NPC the matrix can be one frame stale, which V1 means no line can see. Pose-relative checks are unaffected. | Do not call the update (that would be a new game call). Read and print the dirty bit (`+0x6C`, bit 19) with line 9. |
| V9 | Low | `:1203-1250`, `:1735`, `:1785` | While the window is open (expanded), every UI frame copies the whole `ProbeView` (about 20 KB, now including the skeleton arrays) and builds about 40 `std::format` strings for v2. `RunV2` runs on every game frame while the window is open. That is fine for a probe, but it must not be carried into the ESP. | Nothing for the test. In the real ESP, compute on the game thread and publish only the line endpoints. |
| V10 | Low | `:1813-1830` | `OnDraw3D` holds `m_ViewMutex` across up to 399 `DrawLine3D` calls. There is no deadlock path: the game thread never calls into the renderer while holding it. But the game thread's `PublishResult` waits for the draw. | Copy the endpoints out under the lock, then draw. |
| V11 | Low | `:1080` | The line 5 text prints `m_Missing - 1` as a `size_t`. After a fault at the first lookup (`m_Missing == 0`, head -1) it wraps to 18446744073709551615. Cosmetic only. | Clamp at 0. |

No Critical findings. I found no crash path.

## Weak-evidence list (PASS lines that can pass on wrong data)

- **Line 2:** length `>= n` and readable. Any readable pointer pair `>= 4n` apart passes. Line 3 is what backs it.
- **Line 3:** no cycles and range `[-1, n)`. A non-parent int table can pass. Stronger: grade `parent[i] < i` (V7).
- **Line 4:** a sane-looking header plus readable pointers. Garbage can pass. Lines 5 and 6 back it.
- **Line 5:** head found and distinct. It says nothing about whether the value is the head. Stronger: line 6 round trip on all IDs (V4).
- **Line 6:** strong when `map[7] != 7`. Weak when the head index is 7 (an identity table passes) (V4).
- **Line 7:** the chain reaches `map[1]`. Both come from the same two unverified tables. Fairly good, but a monotone fake parent table plus a fake pelvis index can pass. Stronger: the V4 round trip covers the pelvis index.
- **Line 8:** one band 0.9 to 1.8 for both postures. A chest or neck index passes (V2). Head vs neck is not checked.
- **Lines 8 and 9 PASS under either convention.** The research says height can't separate conj from plain at the pelvis, so a green line 8 is no evidence for conj.
- **Line 9:** the same number as line 8 when W is upright. Blind to yaw and translation (V1). The standing or seated band is chosen by whichever fits (V2).
- **Line 10:** blind to yaw and translation (V1). A left/right swap is invisible. The hand check silently drops out when line 9 did not run.
- **Line 10b:** depends on the pose, may never decide (V5). Its PASS needs conj ≤ 0.10 and a gap ≥ 0.03, which an asymmetric pose can produce either way.
- **Overlay:** the only check of yaw, position and the convention. It is drawn green whatever lines 5, 6 and 9 say. Colour it by the line 6 / line 9 state, or say so in the test plan.

## Checked and fine

- **Map lookup**
  - Bucket count 0 is guarded twice: the line 4 gate and `:420`.
  - The bucket index is `% nb`. The bucket and node reads go through `ReadValue` (alignment and `IsReadable`) under the SEH in `RunV2`.
  - The chain is capped at 64 steps and the node index at 65536 (`12 * 65536` cannot overflow; a wrapped garbage base fails `IsReadable`).
  - The offsets match the exe bytes at `0x10FD0B0..0x10FD10D`: count +0, bucket count +8 (32-bit `div`), buckets +0x10, nodes +0x18, key +4, next +0, `0xFFFFFFFF` empty. FNV-1a matches by `static_assert` against the game's inlined constants.
- **Parent table:** begin non-null and 4-aligned, `end >= begin` checked before the unsigned subtraction, `len < n` FAILs, and only `n * 4 <= 1600` bytes are copied. All later indexing is `< n`, and the walks are capped at n steps.
- **rig2global**
  - Offsets match `0x10FD9F2..0x10FDA08`: `+0xF8`, flags `+0x108`, bit 62 (`shr 0x3e; test cl,1`).
  - Only indexed with the head index (`< n`), checked read. The inline case only WARNs.
- **Math**
  - `RotConj` matches the recipe literally (`c = 2*cross(v,u); v + w*c + cross(c,u)`). By hand: q = 90° about z, v = x gives (0, -1, 0). The `static_assert`s pin it, and `RotPlain` gives +y.
  - Walk stops at `parent <= 0`, `par >= n` returns false, depth capped at n, every used entry `IsSaneEntry`, result finite and `< 10 m`.
  - `ToWorld` is the row-vector form `x*XAxis + y*YAxis + z*ZAxis + Trans`. SDK `SMatrix43` is packed `SVector3 XAxis, YAxis, ZAxis, Trans` at 0, 0xC, 0x18, 0x24.
- **NaN:** non-finite model or world values become INVALID, MathFailed or line 9 FAIL before any band comparison. A NaN can't reach a PASS.
- **10b direction:** gap = plain − conj; PASS needs gap ≥ 0.03, FAIL on −gap ≥ 0.03, and a tie or small difference WARNs. Plain invalid also WARNs.
- **Build gate:** the PE timestamp (`e_lfanew` + 8, checked reads) equals `0x6B128685` on the exe copy (pefile). It is checked every frame before `RunV2`, so no v2 read happens on another build.
- **Calls, writes, hooks**
  - No new game calls: v2 calls nothing in the game, and `0x10FD0B0` appears only in a comment.
  - No writes to game memory.
  - No hooks. `OnDraw3D` is an SDK callback, and `DrawLine3D` is the SDK renderer.
- **Freshness**
  - Nothing is cached across frames: `bd`, the map header, the parents and the transform are re-read each frame, and `m_Work` is reset.
  - The overlay refuses results older than 250 ms or from another actor (the view is reset on a selection change).
- **Threading:** the render-thread overlay reads `m_View` under the same mutex the game thread publishes with. There is no unlocked shared data.
- **Ground rules:** nothing in the diff touches online features or installs anything.
- **B1/B2:** fixed as described (see V6 for the remaining gap).
