# Spin visual mod study — Part A: player model facing and updates (`HITMAN3.exe` 3.300.1.0)

Static, read-only study of `C:\Users\superCookie\projects\hitman-aim\re-work\HITMAN3.exe`
(SHA-256 verified via `Get-FileHash`:
`2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F`, matching the expected hash).
Tools used: Python `pefile` + regex scanning over `.text` and the existing `objdump -M intel` listing
`re-work\text.asm`. Reused earlier notes [bone-data-research.md](bone-data-research.md),
[bone-head-index-research.md](bone-head-index-research.md), and [bone-probe-v2.md](bone-probe-v2.md).
No game code was written or executed.

All addresses are **RVAs** (add the module base).
Evidence tags:
- **[SEEN]** directly observed in `HITMAN3.exe`, `text.asm`, or SDK headers (quoted).
- **[INFERRED]** follows logically from `[SEEN]` facts, with the reasoning stated.
- **[GUESS]** only in the "Unknown / could not determine" section.

---

## Summary answers

- **Q1 (Where facing lives):** `ZHitman5` itself does **not** inherit from `ZSpatialEntity`; its `+0x20` is the
  `ICharacterTransformState` interface vptr, not `m_mTransform`. The visible model's orientation lives on the linked
  geometry entity (`ZLinkedEntity`, which inherits from `ZSpatialEntity` at offset `+0x0`), reachable from `ZHitman5`
  via cached `ZSpatialEntity*` at `+0xC0` (and `TEntityRef<ZLinkedEntity>` at `+0xC8`/`+0xD0`). On that
  `ZLinkedEntity`, the authoritative local orientation is `m_vObjectToParentRotation` (`+0x50`, quaternion);
  `m_mTransform` (`+0x20`, packed `SMatrix43`) is a lazily refreshed world-space cache guarded by dirty bit `0x80000`
  at `+0x6C`. During rendering, `ZLinkedEntity` reads `m_mTransform`, computes a transformed pose/matrix stored at
  `+0x278`, and feeds that plus the local bone pose (`+0x228`) into the skinning job.
- **Q2 (Who updates it & survival):** `ZHitman5` registers four `ZGameLoopManager` frame-update delegates (ascending
  priority order). The main gameplay update `0x2e7bb0` (priority `0x3D` / 61, `eUpdatePlayMode`) calls
  `ZSpatialEntity::SetObjectToWorldMatrix` (`0xf47400`) on `[ZHitman5+0xC0]` from the active movement controller
  (`[ZHitman5+0xAA0]`), and optionally from root-motion/IK or pending-transform paths, rewriting the orientation during
  play mode. Because the render skinning job reads `ZLinkedEntity::m_mTransform` (`+0x20`) after the update loop
  completes (and `0x2e9e00` / `0x2e7a80` at priorities `0x4C` / `0x72` were not seen calling `0xf47400`), a mod that
  updates the linked entity's orientation after `0x2e7bb0` (e.g., priority `> 0x3D`, or post-call hook on `0x2e7bb0`)
  would likely be read by rendering for that frame — though exact frame-timing of the render submission call was not
  traced statically.

---

## Q1. Where is the visible model's orientation stored?

### 1.1 `ZHitman5` does not contain `ZSpatialEntity::m_mTransform` at `+0x20`

- **[SEEN]** RTTI complete-object locator hierarchy for `ZHitman5` (`COL 0x2026820`, 53 base entries):
  - `+0x0`: `ZHitman5` -> `ZHM5BaseCharacter` -> `ZEntityImpl` -> `IEntity` -> `IComponentInterface`
  - `+0x18`: `IHM5BaseCharacter`
  - `+0x20`: `ICharacterTransformState` (vtable `0x1de08d8`; `ZHM5BaseCharacter` vtable `0x1d5b218`)
  - `+0x28`: `IBaseCharacter`
  - `+0x2e0..+0x360`: 17 `ZHitman5` interfaces (`ICharacterMovementState` at `+0x320`, etc.)
  `ZSpatialEntity` does **not** appear anywhere in `ZHitman5` or `ZHM5BaseCharacter`'s RTTI hierarchy.
- **[SEEN]** SDK header `ZHM5BaseCharacter.h` confirms `class ZHM5BaseCharacter : public ZEntityImpl, ...`
  (not `ZSpatialEntity`), with `TEntityRef<ZLinkedEntity> m_pGeomLinkedEntityInterface; // 0xC8`.
- **[SEEN]** `ZLinkedEntity` RTTI hierarchy (`COL 0x20ece00`, 11 base entries):
  `+0x0`: `ZLinkedEntity` -> `ZGeomEntity` -> `ZPrimitiveContainerEntity` -> `ZRenderableEntity` -> `ZBoundedEntity`
  -> `ZSpatialEntity` -> `ZEntityImpl` -> `IEntity` -> `IComponentInterface`; `+0xd0`: `IRenderPrimitiveListener`.
- **[SEEN]** `ZHM5BaseCharacter` binds its geometry/linked entity pointers at `0xf8ec2..0xf8f05`:
  ```asm
  00f8ecf: lea rdx, [rip+0x453a692]   ; 0x144633568 (STypeID queried for ZSpatialEntity)
  00f8ed6: call 0x140f19a30           ; QueryInterface
  00f8edb: mov [r14+0xc0], rax        ; cached ZSpatialEntity*
  00f8ee2: mov rax, [r15]
  00f8ee5: mov [r14+0xc8], rax        ; m_pGeomLinkedEntityInterface.m_entityRef
  00f8ef9: lea rdx, [rip+0x453c668]   ; 0x144635568 (same typeid as bone-head-index-research.md)
  00f8f00: call 0x140f19a30           ; QueryInterface
  00f8f05: mov [r14+0xd0], rax        ; m_pGeomLinkedEntityInterface.m_pInterfaceRef (ZLinkedEntity*)
  ```
- **[INFERRED]** Because `ZLinkedEntity` inherits from `ZSpatialEntity` at offset `+0x0`, `[ZHitman5+0xC0]` and
  `[ZHitman5+0xD0]` point to the same `ZLinkedEntity` object when the bound entity is a `ZLinkedEntity`
  (as opposed to a `ZLinkedProxyEntity` or other subtype).
- **[SEEN]** `ICharacterTransformState` slot 5 (`0xfcdd0`, vtable `0x1de08d8+0x28`, `this = ZHitman5+0x20`) reads
  `rbx = [rcx+0xa0]` (= `[ZHitman5+0xC0]`), checks `[rbx+0x6c] & 0x80000`, calls `0xf47f90` if dirty, and unpacks
  `[rbx+0x20]..[rbx+0x4F]` (`SMatrix43`) into a 4x4 matrix. Slots 7, 8, 9, 10 (`0xfce70`, `0xfcec0`, `0xfcf20`,
  `0xfcf70`) do the same on `[rcx+0xa0]`. Slot 6 (`0xfce50`) calls `0xf48e20` on `[rcx+0xa0]`, reading
  `[rcx+0x50]` quaternion.

### 1.2 Candidate orientation fields and their readers

| # | Object / field | Offset | Type / meaning | Evidence of readers / writers | Tag |
|---|---|---|---|---|---|
| 1 | `ZLinkedEntity::m_vObjectToParentRotation` (inherited from `ZSpatialEntity`) | `[ZHitman5+0xC0]` -> `+0x50` | `SVector4` quaternion (authoritative local rotation; translation at `+0x60..+0x68`) | Written by `ZSpatialEntity::SetObjectToWorldMatrix` (`0xf47692 movups [rbx+0x50], xmm0`; translation `+0x60..+0x68` at `0xf4769d..0xf476af`). Read by `ZSpatialEntity::UpdateCachedWorldMat` (`0xf47fc9 movups xmm8, [rbx+0x50]`) and `ZSpatialEntity::GetObjectToParentMatrix` (`0xf48e32 movups xmm6, [rcx+0x50]`). | **[SEEN]** |
| 2 | `ZLinkedEntity::m_mTransform` (inherited from `ZSpatialEntity`) | `[ZHitman5+0xC0]` -> `+0x20` | Packed `SMatrix43` (48 bytes: `+0x20..+0x4F`), **world-space cache** | Refreshed lazily by `0xf47f90` (calls `0x40240` at `0xf481ed`, clears bit 19 `0x80000` of `+0x6C` at `0xf481f2`). Read by `ICharacterTransformState::GetWorldMat` (`0xfcdd0`), `ZSpatialEntity::GetObjectToWorldMatrix` (`0xf490d0`), `ZCollisionManager` bone-world code (pass 2 `0x10fda21`), and `ZLinkedEntity::SubmitSkinningJob` (`0x11cf66e..0x11cf6cd`). | **[SEEN]** |
| 3 | `ZSpatialEntity::m_bWorldTransformDirty` | `[ZHitman5+0xC0]` -> `+0x6C` bit 19 (`0x80000`) | Dirty flag controlling cache rebuild | Set by `0xf486a9 or [rcx+0x6c], 0x80000`; cleared by `0xf481f2 and [rbx+0x6c], 0xfff7ffff`. If set, writing only `+0x20` is overwritten on the next `0xf47f90` call. | **[SEEN]** |
| 4 | `ZLinkedEntity` skinning transform block | `[ZLinkedEntity+0x278]` | Pointer to 64-byte block (current quat+pos `+0x00/+0x10`, prev `+0x20/+0x30`) | Written by `ZLinkedEntity::SubmitSkinningJob` (`0x11cf6d5..0x11cf708`) using `ZLinkedEntity::m_mTransform` (`+0x20`) combined with the matrix passed in `rdx` (`[0x143167278]+0x4210`, likely camera/view matrix `[INFERRED]`). Read by `ZLinkedEntity::BuildSkinningMatricesJob` (`0x11cf7f7 mov rdi, [rcx+0x278]`) and forwarded to `BuildSkinningMatrices` (`0xe72ee0`, `0xe72f9a mov r10, [rsp+0xc0]` -> `0xe725b0`). | **[SEEN]** |
| 5 | `ZLinkedEntity` animated bone pose (output buffer) | `[ZLinkedEntity+0x228]` (prev: `+0x230`) | `ZAnimationBonePose*` (`+0x8` `QV*`, `+0x10` `uint32 count`), parent-relative 32-byte entries | Returned by `ZLinkedEntity` vtable slot `0x368` (`0x11cc340`, valid when `byte[+0x314] & 1` and `count != 0`). Copied to `+0x230` in `0x11cf57f..0x11cf5bf` and `0x11cfa1c..0x11cfa72`. Passed to `BuildSkinningMatrices` (`0xe72ee0`) at `0x11cf809..0x11cf827`. Bone 0 (`ground`) is identity `(0,0,0,-1)` in pass 2 NPC dumps, so orientation of the character body is not normally carried by bone 0, though rotating bone 0/1 would rotate the skinned mesh (`[INFERRED]`). | **[SEEN]** / **[INFERRED]** |
| 6 | `ZRenderBonesPool` entries | `[ZLinkedEntity+0x280]` (curr), `+0x288` (prev) | Allocated pool entries; skinning matrices written at `entry+0x110` | Allocated via `0x13183d0` (pool global `0x31b8e40`) in `0x11cf61a..0x11cf65e`, populated by `0x11cf7d0` -> `0xe72ee0`, then moved to render packet `[rdi+0x40]`/`[rdi+0x48]` and cleared on `ZLinkedEntity` (`0x11cfaf4..0x11cfb24`). `ZRenderGraphNodeLinked::Update` (`0x136b290`) frees `+0xa0` and swaps `+0x98` into `+0xa0`. | **[SEEN]** |
| 7 | `ZRenderGraphNode` transform table entry | `[0x143167370] + (node+0x1C)*0x40` | 64-byte entry: `+0x08` quat (`float4`), `+0x18` translation (`float3`), `+0x24` packed scale, `+0x34` flags | Read by `ZRenderGraphNodeLinked::UpdateTransform` (`0x12437d6..0x1243871`). Exact sync site from `ZSpatialEntity` to `[0x143167370]` was not traced. | **[SEEN]** |
| 8 | `ZMorphemeEntity` network output pose | `[ZMorphemeEntity+0x150]` -> `[+0x18]` -> `+0x110/+0x118` | 32-byte `QV` array (local pose), busy flag `+0x10C` | Source copied into the character pose buffer (pass 1 `0xfe50be..0xfe521c`). | **[SEEN]** |
| 9 | `ZHitman5::m_pCharacter` | `ZHitman5+0xF00` (`+0xF08` iface) | `TEntityRef<ZCharacter>` | `ZCharacter` RTTI (`COL 0x2054ba0`) inherits only from `ZEntityImpl` (no `ZSpatialEntity`). `0x2e0187` reads `[r14+0xf08]` -> `[rax+0x30]` to iterate 26 subcontroller entries (`0x1a0 / 0x10`). Not a transform container itself. | **[SEEN]** / **[INFERRED]** |
| 10 | `ZHitman5` active movement controller | `[ZHitman5+0xAA0]` | Pointer (interface with vtbl `+0x50` / `+0x58`) | Called inside `0x2e7bb0` to produce/accept the character transform (`0x2e8969..0x2e897e call [rax+0x58]`, `0x2e8de2..0x2e8dfa call [rax+0x50]`). Struct layout not mapped. | **[SEEN]** |

### 1.3 What happens when `SetObjectToWorldMatrix` (`0xf47400`) is called

- **[SEEN]** If `m_pTransformParent` (`[rcx+0x80]`) is non-null, `0xf47400` calls `0xf47f90` on the parent if dirty
  and computes the local transform relative to it (`0xf47413..0xf47684`). If null (`0xf47685..0xf476ce`), it converts
  the input matrix rotation to a quaternion (`0x83a10`), writes `[rbx+0x50]` (`m_vObjectToParentRotation`) and
  `[rbx+0x60..+0x68]` (`m_vObjectToParentTranslation`), and tail-calls vtable slot 35 (`+0x118`, `0xf48ae0`).
- **[SEEN]** `0xf48ae0` (`ZLinkedEntity` inherits this same implementation at `0x1f5db58+0x118`) sets bit `0x10000`
  if `[rax+0xb0]()` is non-null and tail-calls `0xf486a0` (`MarkTransformDirtyAndNotify`).
- **[SEEN]** `0xf486a0`:
  1. Sets bit `0x80000` (`m_bWorldTransformDirty`) at `[rcx+0x6c]` (`0xf486a9`).
  2. If `m_pTransformChangeCallBackEvent` (`[rcx+0x18]`) is non-null, immediately calls `0xf47f90`
     (`UpdateCachedWorldMat`) to refresh `m_mTransform` (`+0x20`), packs it (`0x40240`), and invokes every listener
     delegate (`0xf48766..0xf488a4`).
  3. Sets bit `0x20` on `[rdi+0x6c]` (`0xf488a8`), calls vtable `+0x138` if bit `0x800` is set, and walks
     `m_pTransformChildren` (`[rdi+0x88]`, `0xf488c1`).

---

## Q2. Who updates it, and how often?

### 2.1 `ZHitman5`'s frame-update schedule

- **[SEEN]** `ZHitman5::RegisterFrameUpdates` (`0x2e52b0`, called from `0x2e1970`) registers four delegates with
  `ZGameLoopManager` (`[0x143197438]`) via `ZUpdateEventContainer::AddDelegate` (`0xf16f20`):

| Priority | `EUpdateMode` | Function RVA | Observed behaviour | Tag |
|---|---|---|---|---|
| `0x02` (2) | `2` (`eUpdateAlways`) | `0x2e7ab0` | Calls `0x1b36a0` on global `0x2ff8120`; if `[0x1431977d0] != 0` calls `0x480750`. Does not touch `[this+0xC0]`. | **[SEEN]** |
| `0x3D` (61) | `0` (`eUpdatePlayMode`) | `0x2e7bb0` | **Main player update.** Copies `SGameUpdateEvent` into `[this+0x1280]`. Calls `SetObjectToWorldMatrix` (`0xf47400`) on `[this+0xC0]` in three places (below). | **[SEEN]** |
| `0x4C` (76) | `0` (`eUpdatePlayMode`) | `0x2e9e00` | Returns early if `[0x1431977d0] != 0` or `[vtbl+0x1b0]() == 0`. Calls `0x480750`, `0x2ed480`, `0xe26460`, `0xfcd80`, `0x2e9f10`, and loops 37 (`0x25`) subcontrollers at `[this+0xaa8]` calling `vtbl+0x68`. Does **not** directly call `0xf47400`. | **[SEEN]** |
| `0x72` (114) | `0` (`eUpdatePlayMode`) | `0x2e7a80` | Calls `0x1b3270` on global `0x2ff8120` when `[vtbl+0x1b0]() != 0` and `[0x1431977d0] == 0`. Does not touch `[this+0xC0]`. | **[SEEN]** |

- **[SEEN]** `ZUpdateEventContainer::FindOrCreatePriority` (`0xf17b30`) inserts priorities in **ascending** order
  (`0xf17ba3 cmp dword [rax], r14d; jg insert_before_here`). Thus `0x02` -> `0x3D` -> `0x4C` -> `0x72`.
- **[SEEN]** For comparison, other `AddDelegate` (`0xf16f20`) registrations observed in animation/render code:
  - `0x136e9a0` (`0x136ec30`): priority `0x58` (88), mode `2` (`eUpdateAlways`).
  - `0xfe955b` (`0xfea590`, near `ZMorphemeEntity`): priority `0x68` (104), mode `0` (`eUpdatePlayMode`).
  - `0x11c77eb` (`0x11c7850`, countdown timer in `ZLinkedEntity` area): priority `0x68` (104), mode `0` (`eUpdatePlayMode`).

### 2.2 Every `SetObjectToWorldMatrix` (`0xf47400`) call in `ZHitman5::FrameUpdate_Main` (`0x2e7bb0`)

1. **`0x2e8a43` (movement controller path):** **[SEEN]**
   - Calls `[rdi+0xaa0]->vtbl+0x58` (`0x2e8969..0x2e897e`) to populate `[rbp+0x10]` (4x4 transform).
   - If `[rdi+0xc0] != 0`, calls `0xf47400([rdi+0xc0], &rbp+0x10)` unconditionally (no "did orientation change" check
     before calling). Note `0x2e8a1b` checks `byte[rdi+0xc3b]` to clamp/normalize a lane of `[rbp+0x40]`.
2. **`0x2e8e5b` (root-motion / IK flag path):** **[SEEN]**
   - Reads current transform via `0xf490d0([rdi+0xc0], &rbp+0x80)` (`0x2e8cf6..0x2e8d04`).
   - Tests flag `0x100000` on `IIKControllerOwner` (`rdi+0x2f8`, `vtbl+0x120`). If set, gets transform from
     `[rdi+0x90]->vtbl+0x80` (`0x2e8d97..0x2e8da1`), calls `[rdi+0xaa0]->vtbl+0x50` (`0x2e8de2..0x2e8dfa`) and
     `0x3003b0`, then if `[rdi+0xc0] != 0` calls `0xf47400([rdi+0xc0], &rbp+0x10)`.
3. **`0x2fac65` (inside `0x2fa9a0`, called from `0x2e7d89`):** **[SEEN]**
   - Runs when `byte[rdi+0x11c0] != 0` (`0x2e7d6f..0x2e7d89`). Calls `0xf47400([rdi+0xc0], &rsp+0x40)`.

**[INFERRED]** Because `0x2e7bb0` runs every play-mode frame and its `0x2e8a43` branch unconditionally calls
`SetObjectToWorldMatrix` on `[ZHitman5+0xC0]` from `[ZHitman5+0xAA0]` (without checking whether the player moved),
any rotation written *before* `0x2e7bb0` will be overwritten during that same frame.

### 2.3 Would a mod's change survive until draw, and what is the earliest point?

- **[SEEN]** Direct writes only to `m_mTransform` (`+0x20`) are unsafe if `m_bWorldTransformDirty` (`+0x6C` bit 19)
  is set, because `0xf47f90` rebuilds `+0x20` from `+0x50/+0x60`. Calling `SetObjectToWorldMatrix` (`0xf47400`)
  updates `+0x50/+0x60`, marks dirty, and triggers `m_pTransformChangeCallBackEvent` (`+0x18`) which immediately
  recomputes `+0x20` and notifies listeners (such as render/physics subscribers).
- **[INFERRED]** Earliest safe point after `ZHitman5`'s own transform write in a given frame:
  - Immediately after `ZHitman5::FrameUpdate_Main` (`0x2e7bb0`, priority `0x3D`) returns (or a
    `ZGameLoopManager` frame-update delegate with priority `> 0x3D`, e.g. after `0x2e7bb0` and before the render
    skinning submission `0x11cf550`).
  - Note: writing after `0x2e7bb0` without restoring it before the next frame's `0x2e7bb0` may also feed into
    `0x2e8cf6` (`GetObjectToWorldMatrix` on the next frame) or movement/camera systems unless the mod restores the
    original orientation before `0x2e7bb0` runs again. (Side-effect tracing belongs to later parts.)
- **[INFERRED]** Whether the renderer sees a post-`0x2e7bb0` write to `[ZHitman5+0xC0]` depends on `0x11cf550`
  (`ZLinkedEntity::SubmitSkinningJob`) running after that point in the frame, and on whether `ZRenderGraphNode`'s
  cached transform array (`[0x143167370]`) is updated via `m_pTransformChangeCallBackEvent` (`+0x18`).

---

## Byte patterns (all verified unique in `.text`)

Checked with Python `pefile` + `re.finditer` over the entire `.text` section of `HITMAN3.exe` 3.300.1.0
(`hits=1` for every pattern below). `??` marks rel32/variable bytes.

| Function / site | RVA | Unique pattern in `.text` |
|---|---|---|
| `ZHitman5::RegisterFrameUpdates` (at `+0x58`; entry prologue matches both `0x2e52b0` and unregister `0x2e54e0`) | `0x2e52b0` (`+0x58` = `0x2e5308`) | `E8 ?? ?? ?? ?? 84 C0 75 3A 48 8B 0D ?? ?? ?? ?? 44 8D 47 02 48 89` |
| `ZHitman5::FrameUpdate_Always` (prio `0x02`, mode `2`) | `0x2e7ab0` | `48 89 5C 24 08 57 48 83 EC 20 48 8B D9 48 8B FA 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ??` |
| `ZHitman5::FrameUpdate_Main` (prio `0x3D`, mode `0`) | `0x2e7bb0` | `40 55 53 56 57 41 54 41 56 41 57 48 81 EC 00 03 00 00 48 8D 6C 24 20 48 8B 81 80 12 00 00 48 8B` |
| `ZHitman5::FrameUpdate_Post` (prio `0x4C`, mode `0`) | `0x2e9e00` | `48 89 5C 24 18 55 48 83 EC 20 80 3D ?? ?? ?? ?? 00 48 8B EA 48 8B D9 0F 85 E2 00 00 00` |
| `ZHitman5::FrameUpdate_Late` (prio `0x72`, mode `0`) | `0x2e7a80` | `48 83 EC 28 48 8B 01 FF 90 B0 01 00 00 84 C0 74 19 80 3D ?? ?? ?? ?? 00 75 10` |
| `ZHitman5::PendingTransform` (called from `0x2e7d89`) | `0x2fa9a0` | `48 8B C4 53 41 54 41 57 48 81 EC D0 00 00 00 48 89 68 10 48 8B D9 48 8B 89 88 0E 00` |
| `ZHitman5::FrameUpdate_Main` call site 1 | `0x2e8a08` | `80 8F E8 00 00 00 01 48 8B 8F C0 00 00 00 48 85 C9 74 2D 44 38 A7 3B 0C 00 00 74 1B` |
| `ZHitman5::FrameUpdate_Main` call site 2 | `0x2e8e1d` | `48 8B 8F C0 00 00 00 48 85 C9 0F 84 62 FE FF FF 44 38 A7 3B` |
| `ZHM5BaseCharacter::BindGeomLinkedEntity` | `0xf8ec2` | `49 8B 0F 48 85 C9 75 05 49 8B C5 EB 0C 48 8D 15 ?? ?? ?? ?? E8 ?? ?? ?? ?? 49 89 86 C0 00 00 00` |
| `ICharacterTransformState::GetWorldMat` (slot 5) | `0xfcdd0` | `48 89 5C 24 08 57 48 83 EC 20 48 8B 99 A0 00 00 00 48 8B FA F7 43 6C 00 00 08 00 74 08 48 8B CB E8 ?? ?? ?? ?? 0F 10 53 20 48 8B C7` |
| `ZSpatialEntity::SetObjectToWorldMatrix` (at `+0x88`; entry matches 3 sibling copies `0xf47400`/`0xf476e0`/`0xf479c0`) | `0xf47400` (`+0x88` = `0xf47488`) | `04 0B 00 00 44 0F 28 6C 24 60 44 0F 28 64 24 50` (also unique via call site `0x2e8a3f`: `48 8D 55 10 E8 ?? ?? ?? ?? 48 8B D6 48 8B CF E8 ?? ?? ?? ?? 48 8B 8F B0 13 00 00`) |
| `ZSpatialEntity::UpdateCachedWorldMat` | `0xf47f90` | `48 8B C4 53 48 81 EC C0 00 00 00 F7 41 6C 00 00 08 00 48 8B D9 0F 84 6C` |
| `ZSpatialEntity::MarkTransformDirtyAndNotify` | `0xf486a0` | `40 53 48 81 EC B0 00 00 00 81 49 6C 00 00 08 00 48 8B 59 18 48 89 BC 24` |
| `ZSpatialEntity::GetObjectToParentMatrix` | `0xf48e20` | `48 83 EC 18 0F 28 25 ?? ?? ?? ?? 48 8B C2 0F 29 34 24 0F 10 71 50 0F 28` |
| `ZSpatialEntity::GetObjectToWorldMatrix` | `0xf490d0` | `48 89 5C 24 08 57 48 83 EC 20 F7 41 6C 00 00 08 00 48 8B FA 48 8B D9 74 05 E8 ?? ?? ?? ?? 0F 10 53 20 48 8B C7 0F 10 5B 30` |
| `ZUpdateEventContainer::AddDelegate` | `0xf16f20` | `48 89 5C 24 10 48 89 6C 24 18 56 57 41 56 48 83 EC 70 41 0F B6 E9 45 8B` |
| `ZUpdateEventContainer::FindOrCreatePriority` | `0xf17b30` | `40 53 57 41 56 41 57 48 83 EC 28 48 8B D9 48 89 6C 24 58 45 33 FF 44 8B` |
| `ZLinkedEntity::SubmitSkinningJob` | `0x11cf550` | `48 89 5C 24 10 48 89 74 24 18 57 41 56 41 57 48 81 EC 90 00 00 00 0F B6 81 14 03 00 00 45 0F B6` |
| `ZLinkedEntity::BuildSkinningMatricesJob` | `0x11cf7d0` | `40 53 55 56 57 41 55 48 83 EC 70 48 8B F1 48 8B 09 48 8B 01 FF 90 58 03` |
| `BuildSkinningMatrices` | `0xe72ee0` | `48 8B C4 41 56 41 57 48 83 EC 78 4C 8B 94 24 B0 00 00 00 4D 8B D9 45 8B` |
| `ZRenderGraphNodeLinked::Update` | `0x136b290` | `48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 48 83 EC 20 48 8B FA 33` |
| `ZRenderGraphNodeLinked::UpdateTransform` | `0x1243730` | `4C 8B DC 55 53 56 57 41 54 41 56 41 57 49 8D AB C8 FD FF FF 48 81 EC 00` |

---

## Weakest claims (up to three)

1. **`[ZHitman5+0xC0]` and `[ZHitman5+0xD0]` are always the same pointer at runtime.** Both come from
   `QueryInterface` on `r15` at `0xf8ec2..0xf8f05` (`0x144633568` and `0x144635568`), and `ZLinkedEntity` inherits
   `ZSpatialEntity` at offset `+0x0` — so they match for a `ZLinkedEntity`. However, the runtime `STypeID` globals
   are filled at startup, and this was not checked in-game on `ZHitman5` (nor for `ZLinkedProxyEntity`).
2. **No other system rewrites `[ZHitman5+0xC0]` after `0x2e7bb0` (priority `0x3D`) in the same frame.** I checked
   `0x2e9e00` (priority `0x4C`) and `0x2e7a80` (priority `0x72`) directly and found no direct calls to `0xf47400`,
   but `0x2e9e00` calls `0x2ed480`, `0x2e9f10`, and 37 subcontroller `vtbl+0x68` methods, and I did not trace all of
   them or all 212 direct callers of `0xf47400` in the binary (nor indirect callers via `vtbl+0xf8`).
3. **A write after `0x2e7bb0` reaches the drawn frame without being stale.** The skinning path (`0x11cf550` ->
   `0x11cf7d0` -> `0xe72ee0`) clearly reads `ZLinkedEntity::m_mTransform` (`+0x20`), and `0x11cf550` is invoked from
   the render-side function around `0x11cfa90`, but I did not trace the caller of `0x11cfa90` or the writer of the
   `ZRenderGraphNode` transform table `[0x143167370]` to prove exact frame-order and synchronization (including
   worker-thread job timing).

---

## Unknown / could not determine

- Whether the player's `ZLinkedEntity` has a non-null `m_pTransformParent` (`+0x80`).
- Which code writes `ZRenderGraphNode`'s transform table (`[0x143167370]`), and whether it happens via
  `m_pTransformChangeCallBackEvent` (`+0x18`) or a separate sync pass.
- What `ZHitman5`'s `0x2e9e00` subcontroller loop (`[this+0xaa8]`, 37 entries) and `0x2ed480` / `0x2e9f10` do to
  orientation (if anything), and whether any of the `0x6c0000..0x750000` movement callers of `0xf47400` run outside
  `0x2e7bb0`.
- What `[0x143167278]+0x4210` (passed to `0x11cf550`) contains — **[GUESS]** a camera/view transform for
  camera-relative skinning matrices.
- Whether `ZMorphemeEntity` (`0xfea590`, priority `0x68`) writes root orientation anywhere outside the character's
  `ZSpatialEntity`, or whether `0x2e8da1` (`[rdi+0x90]->vtbl+0x80`) is a root-motion query.
- Whether modifying `[ZHitman5+0xC0]` rotation after `0x2e7bb0` also rotates the camera, aim, attachments, or
  physics capsule (deferred to later study parts).
