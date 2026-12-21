# Spin visual mod study — Part B: what else reads the player model rotation (`HITMAN3.exe` 3.300.1.0)

Static, read-only study of `C:\Users\superCookie\projects\hitman-aim\re-work\HITMAN3.exe`
(SHA-256 verified via `Get-FileHash`:
`2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F`, matching the expected hash).
Tools used: Python `pefile`, RTTI vtable lookup, `.pdata` function bounds, and `re-work\text.asm` (`objdump -M intel`).
Reused [spin-part-a.md](spin-part-a.md), [bone-data-research.md](bone-data-research.md),
[bone-head-index-research.md](bone-head-index-research.md), and ZHMModSDK headers under
`ZHMModSDK\ZHMModSDK\Include\Glacier\`. No game code was written or executed.

All addresses are **RVAs** (add the module base).
Evidence tags:
- **[SEEN]** directly observed in `HITMAN3.exe`, `text.asm`, or SDK headers (quoted).
- **[INFERRED]** follows logically from `[SEEN]` facts, with the reasoning stated.
- **[GUESS]** only in the "Unknown / could not determine" section.

---

## Summary answers

- **Q3 (What else reads the Part A model rotation?):** Several player systems read `[ZHitman5+0xC0]` / `[ZHitman5+0xD0]`
  either directly or through `ICharacterTransformState` (`ZHitman5+0x20`, vtable `0x1de08d8`, slots 5–10/11/13):
  - **(a) Third-person camera:** Primary non-VR orbit yaw/pitch come from mouse/stick input, **not** the model.
    However, a camera offset helper (`0x734cf3..0x734d1e` -> `0x7372e0`) reads the full `GetWorldMat` matrix (rows 0–3),
    and a VR-gated path (`0x7391a0`) derives camera yaw directly from model forward.
  - **(b) Reticle / held-item / throw targeting:** Aim and throw **direction** read `ZHM5MainCamera`
    (`[ZHitman5+0x13b0]`, and `ZAimViewAccessor_HM5MainCamera`), **not** the model rotation. However, throw release
    origin (`0x6d8d20`) and weapon hand/bone queries (`0x6ea135..0x6ea188`, `r_hand`/`l_hand`/`spine1`) read
    `ICharacterTransformState` (`GetWorldMat` / bone transform slot 13), so item/hand origins rotate with the model.
  - **(c) Walking and movement direction:** `ZHM5MovementLocomotion` (`0x6c8930`) reads **both** `ZHM5MainCamera`
    forward and `[ZHitman5+0xD0]` negated forward (`0x6c8eb4..0x6c8efb`) to compute the turn-angle delta fed to
    morpheme animation (`0x654ad0`, param `0x11`).
  - **(d) Other player systems:** Right after `SetObjectToWorldMatrix` (`0x2e8a43`), `0x2e7bb0` passes the model's
    `GetWorldMat` to `[ZHitman5+0xbf0]` (`0x6ed490`) and `[ZHitman5+0xbe8]` (`0x6e1b70`, morpheme wrapper).
    `ZAttachmentHandler` attaches/updates child items via bone transforms and `0xf48e20`, so held/holstered items
    spin with the body. `ZCollisionManager` (`0x10fd3d0`, from pass 2) reads `ZLinkedEntity::m_mTransform` for bone
    hitboxes. `ZHeroIKController` reads the morpheme network instance directly (not `0xf490d0`/`0xf47f90`), and a
    vertical `PxCapsuleController` is yaw-symmetric.
  - **Mitigation:** Most gameplay side effects (a, b, c, root-motion seed `0x2e8cf6`, bone hitboxes) are avoided if the
    mod **only rotates `[ZHitman5+0xC0]` after `0x2e7bb0` and restores the original rotation before the next frame's
    update/camera/physics runs**. Attachments spinning with 47 and the upper-body pose turning rigidly with the mesh
    are inherent to rotating the whole `ZLinkedEntity` root.
- **Q4 (Do NPC AI facing / vision cones read the player model's rotation?):** Not seen in the sensor code checked.
  `ZSharedVisibilitySensor2` (`0x42b67c..0x42b6cb`, `0x42bc57..0x42bc7a`) only unpacks world **position** (`+0x40`),
  and `0x41f000..0x433000` has zero calls to `0xf490d0` or `0xf48e20`. One full-matrix read (`0x4229cf..0x422a1c`)
  exists in that region on an unidentified `ZSpatialEntity` queried from `rsi`.

---

## Shared gateway: `ICharacterTransformState` (`ZHitman5+0x20`)

Before examining each system, note that most callers reach the Part A `ZLinkedEntity` (`[ZHitman5+0xC0]` /
`[ZHitman5+0xD0]`) through `ICharacterTransformState` at `ZHitman5+0x20` (vtable `0x1de08d8`):

| Slot / offset | Function | Reads from | Returns | Tag |
|---|---|---|---|---|
| 5 (`+0x28`) | `0xfcdd0` | `[rcx+0xa0]` (= `[ZHitman5+0xC0]`), flushes dirty `0x80000` via `0xf47f90` | Full 4x4 world matrix (`+0x20..+0x4F` unpacked) | **[SEEN]** |
| 6 (`+0x30`) | `0xfce50` | `[rcx+0xa0]` -> calls `0xf48e20` | Local matrix (reads quat `+0x50`) | **[SEEN]** |
| 7 (`+0x38`) | `0xfce70` | `[rcx+0xa0]` (`+0x40` only) | World translation only | **[SEEN]** |
| 8 (`+0x40`) | `0xfcec0` | `[rcx+0xa0]` (`+0x20`, `+0x30`, `shufps 0x4f`/`0x38`, negated) | Negated world Y/forward axis (row 1) | **[SEEN]** |
| 9 (`+0x48`) | `0xfcf20` | `[rcx+0xa0]` (`+0x20`, negated) | Negated world X axis (row 0) | **[SEEN]** |
| 10 (`+0x50`) | `0xfcf70` | `[rcx+0xa0]` (`+0x30`, `+0x40`, `shufps 0x4e`) | World Z axis (row 2) | **[SEEN]** |
| 11 (`+0x58`) | `0xff090` | `[rcx+0xb0]` (= `[ZHitman5+0xD0]`) -> `vtbl+0x300` | Translation only (`[rax+0x24..+0x2c]`) | **[SEEN]** |
| 13 (`+0x68`) | `0xff150` | `[rcx+0xb0]` (= `[ZHitman5+0xD0]`) -> `vtbl+0x310` | Forwards to `ZLinkedEntity` bone transform getter | **[SEEN]** |

- **[SEEN]** `0xff150`: `mov rcx, [rcx+0xb0]; mov rbx, rdx; mov rax, [rcx]; call [rax+0x310]; mov rax, rbx; ret`.
- **[SEEN]** `0x2e7bb0` also calls `0xf490d0` (`GetObjectToWorldMatrix`) directly on `[ZHitman5+0xC0]` at `0x2e8d04`
  and `0x2e8ebc`.

---

## Q3. System-by-system analysis

### (a) Third-person camera: position and direction

- **[SEEN]** `ZHM53rdPersonCamera` (RTTI vtable `0x1e4b868`) drives `ZHM5MainCamera` (`[rbx+0x10]` / `[rsi+0x10]`,
  confirmed by `add rcx, 0xd0` for `ICameraEntity` at `0x733a68`, `0x737874`, matching `ZCameraEntity.h`).
- **[SEEN]** Camera yaw (`[rdi+0xf4]`) and pitch (`[rdi+0xf0]`) are updated directly from mouse/stick input
  (`[rbp+0x50]`) inside `0x7335c0` (`0x7337e6..0x7339dc`), clamped to pitch limits `[rdi+0x5c4]`/`[rdi+0x5c8]` and
  optional yaw bounds around `[rdi+0x430]`. It writes the final transform to `ZHM5MainCamera` (`[rbx+0x10]`) via
  `0xf476e0` (`0x73358c`, `0x73ab1b`).
- **[SEEN]** Two non-VR camera helpers call `ICharacterTransformState::GetWorldMat` (`ZHitman5+0x20` -> `vtbl+0x28`):
  1. `0x734cf3..0x734d1e`:
     ```asm
     0734cf3: mov rcx, [r15+0x20]   ; ZHitman5*
     0734cf7: add rcx, 0x20         ; ICharacterTransformState
     0734cfb: mov rax, [rcx]
     0734cfe: call [rax+0x28]       ; GetWorldMat -> 0xfcdd0
     ...
     0734d1e: call 0x1407372e0
     ```
     Inside `0x7372e0` (`0x737302..0x73742c`), **all four rows** (`[rax]`, `[rax+0x10]`, `[rax+0x20]`, `[rax+0x30]`)
     are used to transform a local offset vector into world space (also called from `0x739087`).
  2. `0x73ab2d..0x73ab78`: calls `vtbl+0x28` (`GetWorldMat`) on `[rbx+0x20]+0x20`, then **only** adds translation
     row `[rax+0x30]` (`0x73ab78 addps xmm0, [rax+0x30]`).
- **[SEEN]** A VR-gated function `0x7391a0` (checks `BYTE PTR [0x14319774c]` and `0x143197748`/`0x14319774f`, same
  VR boilerplate as `0x7333e0..0x733433`) reads `ICharacterTransformState` slot 8 (`+0x40`, negated Y/forward row)
  at `0x739222..0x739232`, runs `atan2(y, x)` (`0x141b3375c`), wraps to `[0, 2pi]`, and writes camera yaw `[rbx+0x2c]`
  (`0x73927a`).
- **[SEEN]** Other `0xf47f90` sites scanned in `0x731d00..0x73d000` read `ZHM5MainCamera` (`[rcx+0x10]` at `0x733558`,
  `0x736a5d`, `0x737867`, `0x739cdd`), target/anchor entities (`[r15+0x298]` at `0x73447a`, `[rdi+0x2c8]` at
  `0x736b9b`, both reading `+0x40` translation only), or `[rbx+0x258]` (`0x73a3f6`, full matrix).
- **[INFERRED]** For non-VR play, primary camera direction/orbit is independent of the model's rotation, **but** the
  camera offset transform in `0x7372e0` *would* rotate the camera pivot/shoulder offset around 47 if the spun matrix is
  live when `0x734cf3..0x734d1e` (or `0x739087`) runs.
- **Avoidance:** Restore `[ZHitman5+0xC0]` to its unspun orientation before `ZHM53rdPersonCamera` updates (or hook
  around `0x7372e0` / camera update to supply the unspun matrix).

### (b) On-screen reticle and held-item / throw targeting

- **[SEEN]** `ZAimViewAccessor_HM5MainCamera` (vtable `0x1e4d958`) exclusively reads `ZHM5MainCamera` (`[rcx+0x10]`):
  `0x74e2c0` reads position (`+0x40`), `0x74e310` reads forward (`-Z` from `+0x30/+0x40`), and `0x74e360` reads right
  (`X` from `+0x20`).
- **[SEEN]** **Throw aim direction** (`ZHM5ThrowController::0x6e4bc0`):
  - Non-VR (`0x6e4d0b..0x6e4d40`): reads **`ZHM5MainCamera`** (`[ZHitman5+0x13b0]`) forward (`-Z` from
    `[rbx+0x30/+0x40]`).
  - VR (`0x6e4bf9..0x6e4c85`): reads VR pose globals (`0x14316c340..0x14316c4c0`) and calls `0x90e30` (QV -> matrix).
  - Neither branch reads `[ZHitman5+0xC0]` or `ICharacterTransformState`.
- **[SEEN]** `ZHM5ThrowController` (`0x6e5a20..0x6e5ab0`) reads `ZHM5MainCamera` (`[rax+0x13b0]`) position and
  forward; `ZHM5MovementThrow` (`0x6d6c65..0x6d6cb5`) copies `[ZHM5MainCamera+0x2d8]`'s matrix (`+0x430..+0x460`).
- **[SEEN]** **Throw release origin** (`ZHM5MovementThrow::0x6d8d20`):
  - At `0x6d8d66..0x6d8dc0`, calls `ICharacterTransformState::GetWorldMat` (`+0x28`), caching all 4 rows at
    `[rbx+0x4d30..+0x4d60]`.
  - At `0x6d8e2d..0x6d8e6d`, multiplies a local animation/bone offset (`[rsp+0xe0]`, from `0x90e30`) by that cached
    world matrix and stores the world position in `[rbx+0x4da0]`.
- **[SEEN]** `ZHM5ThrowController` also calls `ICharacterTransformState::GetWorldMat` (`+0x28`) at `0x6e5905` and
  `0x6e5d6c` (exact downstream use of `[rsp+0x170]` after `0x6e5be6` was not traced).
- **[SEEN]** **Weapon aiming / firing** (`ZHM5WeaponControl` area `0x6e97e0..0x6f0000`):
  - Reads `ZHM5MainCamera` (`[ZHitman5+0x13b0]`) position/forward at `0x6ea376`, `0x6eb502`, `0x6ec656`, `0x6ec6bb`,
    `0x6ef0a1`, `0x6ef5cb`, `0x6ef5fd`.
  - Calls `ICharacterTransformState::GetWorldMat` (`+0x28`) at `0x6ea147` and **slot 13** (`+0x68` -> `0xff150` ->
    `ZLinkedEntity::vtbl+0x310`) at `0x6ea16f` with bone IDs `0x3a` (`r_hand` = 58), `0x21` (`l_hand` = 33), and `0x3`
    (`spine1` = 3) at `0x6ea14e..0x6ea182`.
  - Calls `ICharacterTransformState` slot 11 (`+0x58` -> `0xff090`, translation only) at `0x6ef695`.
- **[INFERRED]** Reticle/aim/throw **directions** come from `ZHM5MainCamera`, so they do not drift directly from model
  rotation. However, **origins** derived from `GetWorldMat` or hand bones (`0x6d8e2d`, `0x6ea16f`) *will* rotate
  around 47 if the spun rotation is active when `ZHM5MovementThrow` or `ZHM5WeaponControl` runs.
- **Avoidance:** Restore `[ZHitman5+0xC0]` before the next frame's `ZHitman5` / weapon / throw updates run.

### (c) Walking and movement direction

- **[SEEN]** `ZHM5MovementLocomotion::vtbl+0x58` (`0x6c9d50`, called by `ZHitman5::FrameUpdate_Main` `0x2e7bb0`)
  calls `0x6c8930` first (`0x6c9d9c`).
- **[SEEN]** Inside `0x6c8930`:
  - `0x6c8947..0x6c899b`: calls `ICharacterTransformState::GetWorldMat` (`+0x28`) into `[rsp+0x120]` and negates row 1
    (`[rsp+0x130]`, forward/Y axis) into `[rsp+0x80]`.
  - `0x6c8c20..0x6c8c9e`: reads `ZHM5MainCamera` (`[ZHitman5+0x13b0]`) matrix (`+0x20..+0x40`) and negates its Z row
    (`[rax+0x20]`).
  - `0x6c8e85..0x6c8f58`: reads `ZHM5MainCamera` forward (`-Z`, saved at `[rsp+0x50]`) **and** reads
    **`[ZHitman5+0xD0]` (`ZLinkedEntity`)** negated Y/forward axis (`0x6c8eb4..0x6c8efb`), computes:
    ```asm
    06c8f05: call atan2              ; model_fwd angle
    06c8f19: call atan2              ; cam_fwd angle
    06c8f1e: subss xmm6, xmm0        ; delta = model - cam, wrapped to [-pi, pi]
    ...
    06c8f53: mov edx, 0x11
    06c8f58: call 0x140654ad0        ; sets parameter 0x11 on rsi+0x50
    ```
  - `0x6c9162..0x6c91b5` (when `0x2fcc60(ZHitman5, 0x80)` returns 0): reads the negated X axis of an entity returned
    by `IBaseCharacter::vtbl+0x68` (not `[ZHitman5+0xC0]`).
  - `0x6ca4ed..0x6ca516`: calls `GetWorldMat` (`+0x28`) and reads `ZHM5MainCamera` (`[ZHitman5+0x13b0]`).
- **[INFERRED]** Leaving a spun orientation in `[ZHitman5+0xC0]`/`[ZHitman5+0xD0]` into the next frame directly
  corrupts the locomotion turn-angle delta (`0x6c8f1e` -> param `0x11`, likely a morpheme turn/facing input), and
  feeds the spun matrix into `0x2e8cf6..0x2e8d04` (`GetObjectToWorldMatrix` in `0x2e7bb0`, Part A).
- **Avoidance:** Restore the unspun orientation on `[ZHitman5+0xC0]` before `0x2e7bb0` (which calls `0x6c9d50` ->
  `0x6c8930`) runs on the next frame.

### (d) Other player systems (animation, IK, attachments, collision capsule)

| System | Reads Part A fields? | Evidence | Side effect & avoidance | Tag |
|---|---|---|---|---|
| **Animation / morpheme / upper-body aim** | **Yes** (indirectly via `0x2e7bb0` & root matrix) | Right after `SetObjectToWorldMatrix` (`0x2e8a43`), `0x2e7bb0` reads both `ZHM5MainCamera` and `ICharacterTransformState::GetWorldMat` (`+0x28`), passing both into `[ZHitman5+0xbf0]` (`0x6ed490`, `0x2e8ae7`) and `[ZHitman5+0xbe8]` (`0x6e1b70`, `0x2e8ba8`; `[+0xbe8]` caches `m_pMorphemeEntity` and `ZMorphemeNetworkInstance*` at `0x2e16cb..0x2e16fc`). | If the model is spun *after* `0x2e7bb0`, the already-solved pose (head-look, upper-body aim) rotates rigidly with the mesh — inherent to rotating the whole character root. Leaving it spun into the next frame would feed it into `0x6ed490`/`0x6e1b70`; restore before `0x2e7bb0`. | **[SEEN]** / **[INFERRED]** |
| **IK (`ZHeroIKController`)** | **No direct calls seen** | `0xc9fe00..0xca4000` has no calls to `0xf47f90`, `0xf490d0`, `0xf48e20`, or `0xf47400`. `0xca1223..0xca123a` fetches `IMorphemeEntity` slot `0x30` (network instance). `[r14+0xd0]` at `0xca149f` is a `THashMap` bucket pointer (FNV `0x81372d19`), not `ZLinkedEntity`. | Rotating the `ZLinkedEntity` root *after* IK runs rotates the solved pose rigidly (feet/hands stay attached to 47's body, though feet can slide off ground contact points / weapon props if spun mid-pose — unavoidable if the whole model rotates). | **[SEEN]** / **[INFERRED]** |
| **Attachments (`ZAttachmentHandler` & child entities)** | **Yes** | `ZAttachmentHandler` calls `vtbl+0x300` (bone query) and `0xf48e20` (`GetObjectToParentMatrix`) at `0xe23f71`, `0xe24095`, `0xe24201`, `0xe24249..0xe24257`, `0xe242ce`, `0xe24db9`. In `ZSpatialEntity::MarkTransformDirtyAndNotify` (`0xf486a0`, Part A), changing `[ZHitman5+0xC0]` fires `m_pTransformChangeCallBackEvent` (`+0x18`) and walks `m_pTransformChildren` (`+0x88`). | Held and holstered items parented to `ZLinkedEntity` or its bones rotate with the model. Usually desired for a screenshot spin; keeping them unspun while spinning the body cannot be done by rotating `[ZHitman5+0xC0]` alone. | **[SEEN]** / **[INFERRED]** |
| **Collision capsule (`ZCharacterController`)** | **No direct check finished** | RTTI shows `ZCharacterController` (`0x1f556e0`) and PhysX `PxCapsuleControllerDesc`. A vertical capsule is yaw-symmetric, so spinning in place around vertical Z does not alter its footprint. | No yaw side effect for a vertical capsule; if the spin ever tilts pitch/roll, capsule mismatch cannot be avoided without separating the render transform. | **[SEEN]** / **[INFERRED]** |
| **Bone hitboxes (`ZCollisionManager`)** | **Yes** | From [bone-head-index-research.md](bone-head-index-research.md): `ZCollisionManager` vtable `0x1f55810` slot 24 (`0x10fd3d0`) reads `ZLinkedEntity::m_mTransform` (`+0x20`, checking dirty bit `0x80000` at `0x10fda21`) and passes it to `0xE6FEA0`. | Bone-level hitboxes (bullets, raycasts against limbs) rotate with the model while the spun transform is live. Restore before collision/physics runs to avoid persistent hitbox mismatch. | **[SEEN]** / **[INFERRED]** |

---

## Q4. Does NPC code (AI facing, vision cones) read the player model's rotation?

- **[SEEN]** `ZActorManager` (`ZActor.h`) holds `m_pVisibilitySensor` (`+0x10700`, `ZSharedVisibilitySensor2*`) and
  `m_pHitmanSensor` (`+0x10710`, `ZSharedHitmanSensor*`), updated via `0x42fa30` (`0x17028f`) and `0x41f840`
  (`0x17029c`).
- **[SEEN]** Scanning the sensor code region (`0x41f000..0x433000`):
  - **Zero** calls to `0xf490d0` (`GetObjectToWorldMatrix`) or `0xf48e20` (`GetObjectToParentMatrix`).
  - `ZSharedVisibilitySensor2` calls to `0xf47f90` at `0x42b68b`, `0x42b6bf`, and `0x42bc65` only read **`[rbx+0x40]`**
    (world **translation/position**), never rotation rows `+0x20` or `+0x30`.
  - `ZSharedHitmanSensor::Update` (`0x41f840` -> `0x420030`) had no direct `ICharacterTransformState` (`+0x20`) or
    `0xf490d0` calls in `0x41f840..0x421500`.
  - One full-matrix read (`0x4229a3..0x422a1c`) calls `QueryInterface(0x144633568 = ZSpatialEntity)` on `rsi` and copies
    rows 0–2 (`[rdi+0x20..+0x40]`) into `[rbx+0x1a0..+0x1c0]`, which could be an NPC, security camera, or prop (not
    traced).
- **[INFERRED]** Based on this limited check, NPC vision cones and hitman detection do **not** appear to depend on
  the player model's rotation — only position. (A deeper trace of `0x4229a3` and NPC facing/look-at code was outside
  Q4's few-call budget.)

---

## Weakest claims (up to three)

1. **Q4 did not trace `0x4229a3..0x422a1c` or the rest of AI vision/facing code.** It is the one full-matrix read seen
   in `0x41f000..0x433000` (querying `0x144633568`), and we did not verify whether `rsi` there is an NPC, a camera, or
   the player; nor did we inspect AI behavior/facing code outside `0x41f000..0x433000`.
2. **Exact HUD reticle projection and `ZHM5ThrowController::0x6e5905` (`[rsp+0x170]`) were not traced to completion.**
   `Reticle`/`Crosshair` strings (`0x1e97693`, `0x1e96f4b`, `0x1ef8988`) were not followed to their drawing/raycast code,
   and the `GetWorldMat` output stored at `[rsp+0x170]` in `0x6e5905` was not traced past `0x6e5be6`.
3. **Exact identities of `[ZHitman5+0xbf0]` (`0x6ed490`) and `[ZHitman5+0xbe8]` (`0x6e1b70`) are inferred from call
   sites, not RTTI names.** Both receive `ZHM5MainCamera` and `ICharacterTransformState::GetWorldMat` right after
   `0x2e8a43`, and `[+0xbe8]` stores `m_pMorphemeEntity` (`0x2e16cb..0x2e16fc`), but their concrete class names and
   internals were not mapped.

---

## Unknown / could not determine

- Whether the `ZHM5MainCamera` offset helper `0x7372e0` runs during standard third-person play every frame or only in
  specific camera modes/profiles (callers seen: `0x734d1e`, `0x739087`).
- What `ZHM5ThrowController::0x6e5905` and `0x6e5d6c` do with the `GetWorldMat` matrix stored at `[rsp+0x170]` /
  `[rsp+0xc0]` after `0x6e5be6` / `0x6e5db3`.
- Whether the Scaleform/HUD reticle widget performs any read outside `ZHM5MainCamera` /
  `ZAimViewAccessor_HM5MainCamera`.
- Whether `ZCharacterController` (`0x10f6bf0`, `0x10f6ff0`) reads or writes player yaw/rotation.
- Whether `0x4229a3` in `0x41f000..0x433000` reads the player's or an NPC/camera's `ZSpatialEntity` — **[GUESS]**
  probably a perceiver (NPC/security camera) or a generic prop/target rather than player facing, since hitman detection
  normally checks distance/LOS to player position, not which way 47 is facing.
- Exact meaning of `ZHitman5` flag `0x80` checked at `0x6c9151` (`0x2fcc60`) and morpheme parameter `0x11` written at
  `0x6c8f53` — **[GUESS]** `0x11` is a turn/look-angle-relative-to-camera parameter used to blend turn-in-place or
  upper-body/locomotion animations.
