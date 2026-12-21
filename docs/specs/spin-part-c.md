POSSIBLE WITH CAVEATS

Turning Agent 47's character model in place on your screen while the camera stays still is possible, and there is a safe way to do it without interfering with physics, hitboxes, aiming, camera movement, footsteps, or save files. The trick is to spin only the invisible skeleton root right as the game prepares the character's 3D pose for drawing, using a temporary copy of that pose so nothing else in the game ever notices the rotation. The main catch is that weapons, briefcases, and holstered gear are attached separately from the skinning step, so under the safest method they stay facing the original direction while 47 turns. The other catch is that ZHMModSDK does not already list these two drawing functions in its built-in hook table, so the mod has to install its own hooks using the hooking library the SDK already ships with, and switch itself off cleanly during cutscenes, loading screens, and outfit swaps.

---

# Spin visual mod study — Part C: safest approach and failure modes (`HITMAN3.exe` 3.300.1.0)

Static, read-only study of `C:\Users\superCookie\projects\hitman-aim\re-work\HITMAN3.exe`
(SHA-256 verified via Python `hashlib.sha256`:
`2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F`, matching the expected hash).
Built on [spin-part-a.md](spin-part-a.md) and [spin-part-b.md](spin-part-b.md) without redoing their work.
Additional files inspected: `re-work\text.asm` and ZHMModSDK headers/source under
`C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\ZHMModSDK\`.
No game code was written or executed. Only this notes file was added.

All addresses are **RVAs** (add the module base).
Evidence tags:
- **[SEEN]** directly observed in `HITMAN3.exe`, `text.asm`, or SDK headers (quoted).
- **[INFERRED]** follows logically from `[SEEN]` facts, with the reasoning stated.
- **[GUESS]** only used where explicitly marked "unknown".

---

## Q5. Smallest safe way to turn the model

### Option comparison

1. **Change only `[ZLinkedEntity+0x278]` inside `ZLinkedEntity::SubmitSkinningJob` (`0x11cf550`) — REJECTED (proven ineffective).**
   - **[SEEN]** Both `SubmitSkinningJob` (`0x11cf550`, lines `0x11cf657..0x11cf708`) and a second batch loop
     `0x123f010` (`0x123f174..0x123f238`) copy `ZLinkedEntity::m_mTransform` (`+0x20`) and
     `[0x143167278]+0x4210` into `[entity+0x278]`.
   - **[SEEN]** Inside `BuildSkinningMatrices` inner (`0xe725b0`), `[entity+0x278]` (`rsi` at `0xe726a0`) is only
     consumed when `byte[rsi+0x40] > 0` (`0xe726df..0xe7273d`). The main vertex skinning matrix loop
     (`0xe7298d..0xe72b61`) multiplies model-space bone matrices (`r15`, built by `0xe71fd0` from
     `[entity+0x228]`) by inverse bind-pose matrices (`rbx`, from `r11+0x150`) and writes
     `RenderBonesPoolEntry+0x110` (`r14`).
   - **[INFERRED]** Rotating `[entity+0x278]` alone would not spin 47's body mesh.

2. **Set `ZLinkedEntity` transform each frame via `Globals::GameLoopManager->RegisterFrameUpdate` (`> 0x3D` apply, `< 0x3D` restore) — ACCEPTABLE ONLY AS FALLBACK (if weapons/props must spin too).**
   - **[SEEN]** Uses the public ZHMModSDK API (`ZGameLoopManager::RegisterFrameUpdate`, `ZGameLoopManager.h:17..20`,
     zero custom hooks) and calls `ZSpatialEntity::SetObjectToWorldMatrix` (`0xf47400`) on `[ZHitman5+0xC0]`.
   - **[SEEN]** Triggers `m_pTransformChangeCallBackEvent` (`+0x18`) and walks `m_pTransformChildren` (`+0x88`) twice
     per frame (apply + restore).
   - **[INFERRED]** Leaves the spun transform live across `0x2e9e00` (priority `0x4C`), `ZHM53rdPersonCamera` offset
     helper (`0x7372e0`), `ZHM5WeaponControl` hand queries (`0x6ea16f`), `ZHM5MovementThrow` release origin
     (`0x6d8e2d`), and `ZCollisionManager` bone hitboxes (`0x10fd3d0`) (Part B).

3. **Hook `ZHitman5::FrameUpdate_Main` (`0x2e7bb0`) (restore pre-call, apply post-call via `0xf47400`) — ACCEPTABLE ONLY AS FALLBACK.**
   - Same mechanism and side effects as option 2, just tightening the restore point immediately before `0x2e7bb0`,
     at the cost of a custom `MinHook` detour.

4. **Hook `BuildSkinningMatrices` (`0xe72ee0`) alone — REJECTED.**
   - **[SEEN]** `0xe72ee0` does not receive `ZLinkedEntity*` (`rcx` is overwritten at `0xe72fe3` with `r15`; arguments
     are `rdx = outMatrices`, `r8d = boneCount`, `r9 = pBoneRig`, `[rsp+0x28] = pPose`, `[rsp+0x38] = pTransformBlock`).
   - **[INFERRED]** Alone it cannot distinguish 47 from NPCs or animated props.

5. **Chosen option: change only the skeleton's root rotation via a paired hook on `ZLinkedEntity::BuildSkinningMatricesJob` (`0x11cf7d0`) + `BuildSkinningMatrices` (`0xe72ee0`), using a `thread_local` scratch copy of `ZAnimationBonePose`.**
   - **[SEEN]** `0x11cf7d0` is the single funnel for both skinning submission paths:
     - `0x11cf550` (`SubmitSkinningJob`, async task thunk `0x11d03f0: add rcx, 8; jmp 0x11cf7d0` via vtable
       `0x1f5e1a8` when `r14b != 0` at `0x11cf76d`, or sync call at `0x11cf7a0` when `r14b == 0`).
     - `0x123f010` (batch skinning loop, sync call at `0x123f262`).
   - **[SEEN]** `0x11cf7d0` receives `rcx = SSkinningJobData*` where `[rcx+0x00]` is `ZLinkedEntity*` (`0x11cf7de`),
     `[rcx+0x08]` is `curr` pool entry (`0x11cf7f0`), and `[rcx+0x10]` is `prev` pool entry (`0x11cf8be`).
   - **[SEEN]** `0xe72ee0` reads `pPose` (`ZAnimationBonePose*`) directly from stack argument 5 (`0xe72eeb mov r10,
     [rsp+0xb0]` after `push r14; push r15; sub rsp, 0x78`).
   - **[INFERRED]** Passing a `thread_local` copied `ZAnimationBonePose` with only bone 0's quaternion rotated means
     **zero writes to any game memory**: `m_mTransform`, `m_vObjectToParentRotation`, `m_bWorldTransformDirty`,
     `ICharacterTransformState`, `ZCollisionManager`, `ZHM53rdPersonCamera`, `ZHM5WeaponControl`,
     `ZHM5MovementThrow`, `ZHM5MovementLocomotion`, `ZHM5FootstepEventConsumer`, `ZSaveSlotManager`, and
     `m_pTransformChangeCallBackEvent` are completely untouched.

### Numbered implementation plan (chosen option)

1. **Gate and compute spin angles on the game thread** using `Globals::GameLoopManager->RegisterFrameUpdate`
   (`Glacier/ZGameLoopManager.h:17..20`, `EUpdateMode::eUpdatePlayMode`).
   - Resolve `ZHitman5*` via `SDK()->GetLocalPlayer()` (`IModSDK.h:259`), then cache
     `ZLinkedEntity* target = [player + 0xC0]` (same as `[player + 0xD0]` for `ZLinkedEntity`, Part A §1.1) into an
     `std::atomic<uintptr_t>`.
   - Gate off (set `g_SpinEnabled = false`, reset angle to `0.0f`) unless the scene is playing, unpaused, and no
     cutscene/sequence is active (see Q6).
   - Advance `g_PrevAngleRad` and `g_CurrAngleRad` (both `std::atomic<float>`, **radians**) using
     `SGameUpdateEvent::m_GameTimeDelta`.

2. **Locate both hook targets via unique `.text` byte patterns** (checked with Python `pefile` + `re.finditer` over
   the entire `.text` section of `HITMAN3.exe`, RVA `0x1000`, size `0x1b62800`; **`hits=1`** for both):

   | Function | RVA | Unique pattern in `.text` |
   |---|---|---|
   | `ZLinkedEntity::BuildSkinningMatricesJob` | `0x11cf7d0` | `40 53 55 56 57 41 55 48 83 EC 70 48 8B F1 48 8B 09 48 8B 01 FF 90 58 03` (`hits=1`) |
   | `BuildSkinningMatrices` | `0xe72ee0` | `48 8B C4 41 56 41 57 48 83 EC 78 4C 8B 94 24 B0 00 00 00 4D 8B D9 45 8B` (`hits=1`) |

   *(For reference, other verified unique patterns: `SubmitSkinningJob` `0x11cf550`:
   `48 89 5C 24 10 48 89 74 24 18 57 41 56 41 57 48 81 EC 90 00 00 00 0F B6 81 14 03 00 00 45 0F B6`, `hits=1`;
   `BatchSkinningLoop` `0x123f010`:
   `48 8B C4 55 41 54 41 57 48 81 EC F0 00 00 00 48 63 EA 4C 8B F9 4D 63 E0`, `hits=1`;
   `ZHitman5::FrameUpdate_Main` `0x2e7bb0`:
   `40 55 53 56 57 41 54 41 56 41 57 48 81 EC 00 03 00 00 48 8D 6C 24 20 48 8B 81 80 12 00 00 48 8B`, `hits=1`.)*

3. **Install both hooks using ZHMModSDK's bundled `MinHook` dependency.**
   - **[SEEN]** `ZHMModSDK\CMakeLists.txt:101` links `minhook::minhook` `PUBLIC`, so plugins can call
     `MH_Initialize()` / `MH_CreateHook()` / `MH_EnableHook()` directly, using
     `Util::ProcessUtils::SearchPattern` (`Src\Util\ProcessUtils.h:16..18`) — or an explicit `moduleBase + RVA`
     gated on PE timestamp / SHA-256 — without modifying `ZHMModSDK.dll`.
   - **[SEEN]** `Hooks.h` only exposes pre-registered `Hooks::*` entries created with `PATTERN_HOOK` in
     `Src\Hooks.cpp` (`HookImpl.h:616..621`). Neither `0x11cf7d0` nor `0xe72ee0` is in `Hooks.h`. If you build a
     forked SDK instead of using `MinHook` directly, add two `PATTERN_HOOK` entries and attach via
     `Hooks::...->AddDetour(this, ...)` + `DECLARE_PLUGIN_DETOUR` (`IPluginInterface.h:204`).
   - Uninstall both hooks (`MH_DisableHook` / `MH_RemoveHook`) cleanly on plugin shutdown.

4. **Outer detour on `ZLinkedEntity::BuildSkinningMatricesJob` (`0x11cf7d0`):**
   - Signature: `void __fastcall BuildSkinningMatricesJob(const SSkinningJobData* job)` (where `job->pEntity` is
     `+0x00`, `job->pCurrEntry` is `+0x08`, `job->pPrevEntry` is `+0x10`).
   - If `g_SpinEnabled` and `job != nullptr` and `reinterpret_cast<uintptr_t>(job->pEntity) == g_TargetEntity.load()`:
     set `thread_local` state (`t_SpinActive = true`, `t_CallIndex = 0`, `t_CurrRad = g_CurrAngleRad.load()`,
     `t_PrevRad = g_PrevAngleRad.load()`).
   - Call original `0x11cf7d0(job)`.
   - Always reset `t_SpinActive = false` before returning (use RAII scope guard).

5. **Inner detour on `BuildSkinningMatrices` (`0xe72ee0`):**
   - Signature:
     `void __fastcall BuildSkinningMatrices(void* unused, void* pOutMatrices, uint32_t nBoneCount, const void* pBoneRig, const ZAnimationBonePose* pPose, const void* pTransformBlock)`.
   - Stack verification **[SEEN]**: `0xe72ee0` pushes `r14`, `r15` and subtracts `0x78` (`0x88` bytes total);
     `[rsp+0xb0]` (`0xe72eeb`) = incoming `[rsp+0x28]` (5th arg `pPose`), `[rsp+0xc0]` (`0xe72f9a`) = incoming
     `[rsp+0x38]` (6th arg `pTransformBlock`).
   - If `!t_SpinActive || !pPose || pPose->m_nCount == 0 || !pPose->m_pTransforms`, pass straight through to original.
   - Pick angle: `float angleRad = (t_CallIndex++ == 0) ? t_CurrRad : t_PrevRad;` (call 0 is `curr` at `0x11cf827`;
     call 1 is `prev` at `0x11cf99f`, only executed when `job->pPrevEntry != nullptr`).
   - Copy `pPose` into a `thread_local` scratch buffer:
     - `size_t count = pPose->m_nCount;`
     - `size_t tailBytes = (pPose->m_bHasTail != 0) ? (count * 12) : 0;` **[SEEN]** (`0xe72f8c..0xe72fc7`:
       `rcx = rbx + count * 0x2c + 0x20`, `r8 = rbx + count * 0x20 + 0x20`, `rcx - r8 = count * 12`).
     - Copy `(count + 1) * 32 + tailBytes` bytes from `pPose->m_pTransforms` (the extra `+1` slot matches
       `0x11cf5c7..0x11cf5d6` and `0x11cfa5a..0x11cfa69`).
     - Build a `thread_local` `ZAnimationBonePose` header copied from `*pPose`, with `scratchHeader.m_pTransforms`
       pointing to the scratch buffer.
   - Rotate **only** `scratchTransforms[0].m_Rotation` (bone 0, `ground`):
     `qYaw = (0.0f, 0.0f, sinf(angleRad * 0.5f), cosf(angleRad * 0.5f))`, multiply `qOut = normalize(qYaw * qOrig)`.
   - Call original `0xe72ee0(unused, pOutMatrices, nBoneCount, pBoneRig, &scratchHeader, pTransformBlock)`.

6. **Fields, units, thread, and invariants:**

   | Item | Value | Tag |
   |---|---|---|
   | **Target entity filter** | `job->pEntity` (`[rcx+0x00]`) compared to `[ZHitman5+0xC0]` | **[SEEN]** |
   | **Pose header (`ZAnimationBonePose`)** | `+0x08`: `SQV* m_pTransforms`; `+0x10`: `uint32_t m_nCount`; `+0x18`: `uint8_t m_bHasTail`; `+0x19`: `uint8_t` | **[SEEN]** (`0x11cf59b..0x11cf5df`, `0xe72f05..0xe72f7d`) |
   | **Bone 0 `SQV` (`m_pTransforms[0]`, 32 bytes)** | `+0x00`: `m_Rotation` unit quaternion `(x, y, z, w)`, dimensionless (norm 1; NPC dumps show `(0, 0, 0, -1)` double-cover identity); `+0x10`: `m_Translation` `(x, y, z, w)` in **meters** | **[SEEN]** / **[INFERRED]** |
   | **Mod angle** | **Radians** (`deg * pi / 180.0f` if UI uses degrees); Z-up yaw quaternion `(0, 0, sin(θ/2), cos(θ/2))` | **[INFERRED]** |
   | **Thread** | Runs on **either** a worker thread (async path via `0x11cf76d` / vtable `0x1f5e1a8` -> `0x11d03f0`) **or** the calling render-prep thread (sync paths `0x11cf7a0` and `0x123f262`). `thread_local` scratch buffer + `std::atomic` inputs make both safe. | **[SEEN]** / **[INFERRED]** |
   | **Must stay consistent** | Leave `m_Translation` (`SQV+0x10`) untouched; normalize `m_Rotation` to unit length; copy the extra slot at index `count` and the `count * 12` tail (if `m_bHasTail != 0`); never mutate `[entity+0x228]` or `[entity+0x230]` in place (or `0x11cfa1c..0x11cfa72` copies `curr` into `prev` and compounds the spin every frame); leave `m_mTransform`, `m_vObjectToParentRotation`, and `m_bWorldTransformDirty` (`+0x6C` bit `0x80000`) untouched. | **[SEEN]** / **[INFERRED]** |

*Fallback note:* If held/holstered weapons **must** spin with 47, use option 2 (`RegisterFrameUpdate` calling
`0xf47400` on `[ZHitman5+0xC0]`, restoring before `0x2e7bb0`), accepting the Q6 caveats on camera offset, aiming
origins, bone hitboxes, and transform callbacks.

---

## Q6. What could go wrong?

One line each, with evidence or `"unknown"`:

- **Collision and physics shapes that turn with the entity:** Under the chosen skeleton-only hook (Q5), `ZSpatialEntity` and `ZCollisionManager` (`0x10fd3d0`, reads `m_mTransform` `+0x20`, Part B) are never touched, so capsules and bone hitboxes stay unrotated; under the fallback `0xf47400` approach, bone hitboxes turn with the entity while the vertical `PxCapsuleController` stays yaw-symmetric (Part B). **[SEEN]** / **[INFERRED]**
- **Animation blending (and motion blur / TAA):** Under Q5, morpheme and `ZHM5MovementLocomotion` (`0x6c8f1e` -> param `0x11`, Part B) never see the spin; however, if `t_PrevRad` does not match the previous frame's angle during the second `0xe72ee0` call (`0x11cf99f`), or if the mod mutates `[entity+0x228]` in place before `0x11cfa1c..0x11cfa72`, motion blur smears or rotation compounds every frame. **[SEEN]**
- **Footsteps:** `ZHM5FootstepEventConsumer` calls `0xf47f90` at `0x1a5d44` and `0x1a673d` (exact downstream use of rotation vs position is **unknown**); under the chosen skeleton-only hook, `m_mTransform` is untouched so footsteps are unaffected. **[SEEN]** (call sites) / **unknown** (rotation use in fallback)
- **Cutscenes and loading screens (when must the effect switch off):** Switch off whenever `0x1431977d0 != 0` (pause flag: `0xf15e60` writes `1` with `"Paused"`/`"PlayMode"`, `0xf15f70` writes `0` with `"Resumed"`), when `ZEntitySceneContext::m_LoadingStage != ESceneLoadingStage::eLoading_ScenePlaying` (`ZScene.h:58..60`), when `ZLevelManager` state != `EGS_Playing` (`ZLevelManager.h:19`), when `SDK()->GetLocalPlayer()` is null or `[player+0xC0]` changes (level load / outfit swap), or when a `ZSequenceEntity` cutscene is active (detection hook **unknown**; `ZSequenceEntity` vtable `0x1f8d918` exists and reads `0xf47f90` at `0x13f506e`, `0x13f580a`). **[SEEN]** / **unknown** (active-cutscene flag)
- **Saving and loading:** `ZSaveSlotManager` (`0x13db000..0x13df000`) has zero direct calls to `0xf47f90`/`0xf490d0`/`0xf48e20`/`0xf47400`, and `ZHitman5`'s `ISavableEntity` is at `+0x300` (vtable `0x1de0270`); under the chosen skeleton-only hook nothing persisted in entity state changes, while under the fallback `0xf47400` approach a mid-frame save could capture a spun orientation (exact serialization path **unknown**). **[SEEN]** / **unknown** (fallback serialization)
- **Anything that makes the user's own aiming wrong:** Under the chosen skeleton-only hook, aiming is unaffected because `ZHM5MainCamera`, `ZAimViewAccessor_HM5MainCamera`, `ZHM5ThrowController`, `ZHM5WeaponControl`, and `ZLinkedEntity::m_mTransform` are untouched; under the fallback `0xf47400` approach, reticle *direction* still comes from `ZHM5MainCamera`, but camera shoulder offset (`0x7372e0`), throw release origin (`0x6d8e2d`), and weapon hand queries (`0x6ea16f`, `r_hand`/`l_hand`/`spine1`) rotate around 47 (Part B). **[SEEN]** / **[INFERRED]**
- **Held/holstered attachments drifting away from 47 (skeleton-only caveat):** `ZAttachmentHandler` uses `vtbl+0x300` and `0xf48e20` (Part B), not `BuildSkinningMatrices` output, so held weapons, briefcases, and holstered gear stay unspun while 47's body turns. **[SEEN]** / **[INFERRED]**
- **Frustum culling / bounding box mismatch (minor):** Under the skeleton-only hook, the `ZRenderGraphNode` transform table (`[0x143167370]`) and bounds stay unrotated; an in-place yaw spin keeps the body centered, though an outstretched limb/item could poke slightly past the box — **unknown** whether culling triggers noticeably. **unknown**

---

## Five claims an implementer must re-check (and cheapest check for each)

1. **Bone 0 is the sole ancestor of every visible mesh bone in 47's rig (no detached bone with parent `-1` other than bone 0).**
   - *Cheapest check:* In the logging-only check below, dump `pBoneRig`'s parent array (or inspect `BoneProbe` v2's existing parent dump) for 47's current outfit and confirm only index 0 has parent `-1`.
2. **Tail size formula when `pPose->m_bHasTail != 0` is `m_nCount * 12` bytes.**
   - *Cheapest check:* Log `pPose->m_bHasTail`, `pPose->m_nCount`, and check `0xe72f8c..0xe72fc7` matches the actual allocation size in the logging-only check (test on an outfit with facial/extra bones if `m_bHasTail` is non-zero).
3. **`BuildSkinningMatrices` (`0xe72ee0`) is called at most twice per `BuildSkinningMatricesJob` (`0x11cf7d0`) for 47: call 0 = `curr` (`+0x228`), call 1 = `prev` (`+0x230`).**
   - *Cheapest check:* Increment a `thread_local` counter inside `0x11cf7d0` and log `(callIndex, pPose == entity+0x228, pPose == entity+0x230, job->pPrevEntry != nullptr)` for 10 frames.
4. **The `ZLinkedEntity*` cached in `[ZHitman5+0xC0]` matches `job->pEntity` for 47's body mesh (and does not change unexpectedly without a swap/reload).**
   - *Cheapest check:* Log `[player+0xC0]`, `[player+0xD0]`, and whether `job->pEntity == [player+0xC0]` hits once per rendered frame (also test after changing disguises).
5. **The `ZHM5` pause flag (`0x1431977d0`) and `ESceneLoadingStage` correctly gate off play during pause, main menu, and loading screens — plus confirm whether `0x11cf7d0` runs on worker threads in normal play.**
   - *Cheapest check:* Log `GetCurrentThreadId()` inside `0x11cf7d0` alongside the game-thread ID, plus `*(uint8_t*)(base + 0x31977d0)` and `m_LoadingStage` while pausing, opening the menu, and reloading a save.

---

## Harmless logging-only check to run in-game first

Before writing any rotation math or copying any pose buffer:

1. Build a read-only plugin that resolves `[player+0xC0]` / `[player+0xD0]` on `RegisterFrameUpdate` (`eUpdateAlways`), reads `*(uint8_t*)(base + 0x31977d0)` and `ZEntitySceneContext::m_LoadingStage`, and records the game-thread ID (`GetCurrentThreadId()`).
2. Install **pass-through** `MinHook` detours on `0x11cf7d0` and `0xe72ee0` (using the two unique patterns above; verify `hits=1` and log the resolved RVAs). **Do not allocate, copy, or modify any pose or matrix.**
3. When `job->pEntity == [player+0xC0]` inside `0x11cf7d0`, set a `thread_local bool` flag, forward unchanged to original `0x11cf7d0`, and clear the flag on exit.
4. Inside `0xe72ee0`, when the `thread_local` flag is true (rate-limited to once per second, plus first 5 frames), log:
   - `GetCurrentThreadId()` vs game-thread ID (confirms sync vs worker thread),
   - `callIndex`, `job->pPrevEntry != nullptr`, `pPose == *(void**)(entity+0x228)`, `pPose == *(void**)(entity+0x230)`,
   - `nBoneCount`, `pPose->m_nCount`, `pPose->m_bHasTail`, `*(uint8_t*)(pTransformBlock + 0x40)`,
   - Bone 0 `m_Rotation` `(x, y, z, w)` and `m_Translation` `(x, y, z, w)` (confirm identity `(0, 0, 0, ±1)` and meters),
   - Whether `pEntity` changes after changing disguises, pausing (`0x31977d0`), reloading, and triggering a cutscene.
5. Pass all arguments completely unmodified to original `0xe72ee0`. Expected result: game looks and behaves identically, and the log answers all 5 re-check claims except the parent-table check (pair with `BoneProbe` v2 dump for claim 1).
