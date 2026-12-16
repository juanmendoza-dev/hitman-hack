# Research: where is an NPC's head?

Date: 2026-12-16. Agent 1 (researcher), read-only. Prompt: `docs/handoff-prompts/agent-1-head-research.md`.
SDK clone `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`, branch `esp` (base `a3e3621f`). Every file:line below
is on `esp`. The headers are identical on `master` (`d5aa0173`): `git diff --stat a3e3621f master` touches only
`ZHMModSDK/Src/Functions.cpp` (one pattern), so "exists on esp" also means "exists on master" for everything here.

## 1. Answer

**No bone path. Maybe one usable shortcut.** The SDK has no function, field or vtable slot that turns a bone
(`BoneId_Enum::HEAD = 7`, `HEAD_ATTACHER = 140`) into a position. `BoneId_Enum` is never used by SDK or mod code. Every
route toward bone data ends at a class the SDK only forward-declares (`ZAnimationBoneData`, `ZAnimatedActor`,
`ZRagdollHandler`, `ZMorphemeNetworkInstance`), so reading it needs offsets nobody has published in this source. That
would mean a disassembler and a running game, which this task can't use (stop condition). The one usable candidate is
`ZSpatialEntity::CalculateBounds` (vtable slot 32): upstream mods call it on every NPC to draw a box, and its top could
stand in for the head **if** the box follows the NPC's pose. Source can't tell whether it does. A short in-game check
can (section 4). Until then the aimbot should use the fallback, head = foot + 1.65 m, which works for standing and
walking NPCs and misses seated, crouched and lying ones.

## 2. Candidates

"Verified" means seen working in our own in-game test on 3.300.1.0. Nothing in this table is verified yet.

| # | Candidate | Source | Returns | Verified? | Write / cache risk | Failure cases |
|---|---|---|---|---|---|---|
| A | `BoneId_Enum` (`HEAD = 7`, `HEAD_ATTACHER = 140`) | `Glacier/Enums.h:39`, `:48`, `:181` | Nothing. Enum only, no function takes it | n/a | n/a | No API. Its only use is as a property type in game entity data (`SCamBone.m_eBoneId = "CAMERA_ATTACHER_01"` in `Mods/Hitmen/Smf/.../multiplayer_hitmen.entity.json`). **Rejected.** |
| B | Morpheme bone data: `ZHM5BaseCharacter::m_pMorphemeEntity` → `ZMorphemeEntity::m_BoneAnimatorInfo.m_pBoneData` | `ZHM5BaseCharacter.h:109` (0x88), `ZMorpheme.h:14-18`, `:36-47` (0xE0) | `ZAnimationBoneData*`, an undeclared type (`ZMorpheme.h:12`) | No | Read-only, but layout unknown | Dead end: bone data layout isn't in the SDK. The field offsets shifted by 8 in `532bce77` (2026-08-27, 3.280); no mod or SDK code reads them. `m_postProcessorGroundWorldPosition` (0xB0) is a ground point, not a head. **Rejected** (needs reverse engineering). |
| C | `ZActor::m_pAnimatedActor` | `ZActor.h:227` (0x10B8), forward decl `ZActor.h:25` | `ZAnimatedActor*`, undeclared | No | n/a | Dead end since `e8682e92` (2021-06-24, added as a pointer only). **Rejected.** |
| D | Ragdoll: `ZHM5BaseCharacter::m_pRagdollHandler`, `ZRagdollHandler_ApplyImpulseOnRagdoll(…, boneIndex, …)` | `ZHM5BaseCharacter.h:106` (0x68), `Functions.h:145-147` | Nothing readable. The only function **applies a force** | No | **Write** (physics impulse) | Not a read path. `ZRagdollHandler` is undeclared. `ZHitman5::m_rRagdollEntity` (`ZHitman5.h:459`) is on the player class only. **Rejected.** Useful evidence: Clumsy's comment `// head = 11` (`Mods/Clumsy/Src/Clumsy.cpp:283`, `e40e0e3d`, 2023) gives the ragdoll impulse's `boneIndex` as 11 for the head and 128/157 for the hands, not 7/33/58 from `BoneId_Enum`. Nothing in the SDK maps between the two, so don't assume a `BoneId_Enum` value indexes any runtime array. (The game itself does consume `BoneId_Enum` as data, see row A; the SDK just doesn't expose that mapping.) |
| E | **`ZSpatialEntity::CalculateBounds(vMin, vMax, 1, 0)`** on the actor's spatial entity | `ZSpatialEntity.h:30`, vtable slot 32 | Axis-aligned box in the actor's **local** space (min, max as `float4`). Head ≈ `m_mTransform` × (centre x, centre y, max z − k) | No | **Unknown.** It's a virtual call into game code. `m_bUpdateBoundsPending` (`ZSpatialEntity.h:78`) suggests a bounds cache it might refresh, the same kind of hidden write `GetObjectToWorldMatrix` does. Not provable from source. | Unknown whether the box follows the pose (seated, crouched, ragdoll) or is a fixed rig box. Unknown what include flag `1` selects; hats, raised arms or a carried item could push the top up. Slot 32 hasn't moved since `7b9c0d6f` (2021-05-19). `4b3f9536` (2026-08-12) only appended slots 42-44 at the end; `df472b3d` only renamed parameters. Upstream callers: DebugMod's "Render position boxes" (`DebugMod.cpp:261-280`, every activated actor, from `OnDraw3D`), Editor (`EntityManipulator.cpp:22`). **The one real candidate.** |
| F | Geometry bounds: `ZHM5BaseCharacter::m_pGeomLinkedEntityInterface` → `ZLinkedEntity` (→ `ZGeomEntity` → `ZPrimitiveContainerEntity` → `ZRenderableEntity` → `ZBoundedEntity`) → `m_vCenter`, `m_vHalfSize` | `ZHM5BaseCharacter.h:111` (0xC8), `ZLinkedEntity.h:5`, `ZGeomEntity.h:7,88,96`, `ZSpatialEntity.h:97-98` (0xA0, 0xAC) | Plain fields, no call | No | None if the fields are just stored values | Same pose question as E, plus an offset (0xC8) that shifted in `532bce77` and that no code reads. The only read of `m_vCenter`/`m_vHalfSize` is on a gate entity (`Editor/Src/EditorServer.cpp:1510`). **Backup to E only**, if E turns out to write. |
| G | Transform-children walk: `m_pTransformChildren`, `m_pTransformNext` on the actor's spatial entity, looking for a head bone-attach entity | `ZSpatialEntity.h:86-88` (0x88, 0x90) | Child spatial entities and their `m_mTransform` | No | Read-only | **Guess.** The game has bone-attach entity classes (`ZActorBoneAttachEntity_EResetMode`, `ZBoneAttachEntity_EResetMode`, `ZHeroBoneAttachEntity_EResetMode`, `ZRagdollAttacherEntity_EResetMode` at `Enums.h:9370`, `:9502`, `:10493`, `:11106`). Nothing shows that NPCs have one on the head or that it's a transform child. Fields added in `639f37ad` (2026-01-27), and no code walks them. Not ranked. |
| H | Raycast with `RAYDETAILS_BONES` via `(*Globals::CollisionManager)->RayCastClosestHit` | `ZCollision.h:13-23`, `:27-30`, `:51`, `:73`, `Enums.h:6671` | Hit point plus `TArray<SBoneCollision>` (`m_nBoneId`, `m_nT`) | No | Query, but the output `TArray` is freed through the game allocator (`TArray.h:54-59`) | Hit test, not a head finder. No mod asks for bone detail. Unknown whether `m_nBoneId` uses `BoneId_Enum` or rig numbering. FreeCam shows a plain ray does hit NPCs (`FreeCam.cpp:283-296`). **Later, maybe**: a line-of-sight or "is this the head" check for the aimbot, not a position source. |
| I | **Fallback: foot + constant** | Foot = `ZSpatialEntity::m_mTransform.Trans` (0x20), verified in-game | Head ≈ foot + (0, 0, 1.65) m | Foot: **yes** (3.300.1.0). Constant: estimate | None (field read) | See below. |

### The fallback in detail (candidate I)

- **Formula:** head = `m_mTransform.Trans` + (0, 0, 1.65). Z is up, metres (probe dump, `docs/reviews/actor-camera-probe-impl.md` section 9).
- **Where 1.65 comes from:** a guess from adult body proportions (about 1.75-1.80 m tall, head centre about
  0.12 m below the crown). Not game data. The probe's camera sitting 1.74 m above 47's feet is a third-person camera
  height, not proof of head height.
- **Tolerance:** a head is about 0.2 m across, so anything more than about 0.1 m off misses a headshot.

| Situation | Expected error (guess) | Result |
|---|---|---|
| Standing, walking | About ±0.1 m (NPC height varies) | Hits most of the time, at the edge of the head |
| Leaning, talking with gestures | 0.1-0.3 m sideways | Often misses to the side |
| Seated | 0.4-0.5 m too high | Misses above the head |
| Crouched | 0.5-0.7 m too high | Misses above the head |
| Lying (sunbed, bed), prone | 1.2-1.5 m too high | Shoots at nothing |
| Knocked out, dead, ragdoll | Too high by about 1.5 m, and the head can also be far to the side of the root | Shoots at nothing. Unknown whether the root follows the ragdoll at all. |
| Stairs, slopes | None extra | Foot follows the floor |

- **Cheap improvements, all reads the probe already does or nearly does:**
  - Skip NPCs where `IActor::IsAlive()` (slot 11, `ZActor.h:41`) is false. It returns "alive" on living NPCs
    in-game. The dead case is not seen yet (the box ESP test covers it).
  - Skip NPCs where `IActor::IsPacified()` (slot 12, `ZActor.h:42`) is true. Same vtable, next slot, **not verified**.
    This removes the knocked-out case, the worst one for the fallback. Whether the aimbot should skip knocked-out NPCs
    is a user decision (section 7).
  - Guess, cheap: skip an NPC whose root up axis (`m_mTransform.ZAxis.z`) is below about 0.9. If the root tilts when
    an NPC is ragdolled, that catches it. Unknown whether it tilts.
  - There's no readable posture flag. The `ZActor` bitfields at 0x1178 (`ZActor.h:229-290`) have nothing named for
    sitting or crouching, and none of them is verified.

## 3. Recommendation

- **Fallback, build it first:** candidate I, head = foot + 1.65 m. Skip NPCs that aren't alive. Skip pacified ones if
  the user agrees. It's a plain field read on data already confirmed in-game, with no new risk. It covers the common
  case, standing and walking NPCs, at about head-edge accuracy.
- **Primary, but only after the section 4 check passes:** candidate E, `CalculateBounds` on the actor's spatial entity,
  called on the game thread in the existing frame update and only for the aimbot's target candidates (not every actor).
  - Head = `m_mTransform` applied to (local centre x, local centre y, local max z − k). Start with k = 0.12 m, then set
    it from the logged numbers. DebugMod uses −0.5 m, but that's for a text label, not a head centre.
  - If the box is not finite, min > max, or its height is outside 0.3-2.5 m, use the fallback for that NPC.
  - Sanity-check: if the bounds point is more than 0.3 m above foot + 1.65, use the fallback. That catches a hat or a
    raised arm pushing the top up.
- **Why this order:** E is the only path the SDK can call today without new offsets. Its slot is old and stable, and
  upstream calls it on every NPC. But its value for aiming rests entirely on one unknown, whether the box follows the
  pose. If it doesn't, it adds nothing over the constant except per-NPC height.

What would change this:

- **The bounds follow the pose** (box top drops at least 0.3 m when an NPC sits, and tracks the head within about
  10 cm): E becomes the primary and I is only used when E fails its checks.
- **The bounds don't follow the pose:** drop E. The aimbot ships with I. A real head position then needs bone data
  from `ZAnimationBoneData` or similar, which means reverse engineering with a disassembler and a running game. That's
  a decision for the user (section 7), not something to guess at.
- **The check shows `CalculateBounds` crashes or returns garbage:** drop E. Look at F only if someone can confirm the
  0xC8 offset.
- **An SDK update** that adds a bone or attach-point API (watch `ZMorpheme.h`, `ZHM5BaseCharacter.h`, `ZActor.h`).

## 4. In-game verification

Two steps. Step 0 needs no new code but does need an install the user has to OK. Step 1 is a small, read-only
extension of the probe window.

### Step 0 (optional, no code): DebugMod's position boxes

DebugMod already draws exactly the `CalculateBounds` box on every NPC: its "Render position boxes" checkbox
(`DebugMod.cpp:79`, drawn at `:261-280`) is off by default. A seated NPC answers the main question in a minute.

- Needs: copying `_build\x64-Release\Mods\DebugMod\DebugMod.dll` (built 2026-12-16 00:09 from the same SDK base;
  DebugMod's source is the same on `probe` and `esp`) into `Retail\mods` and adding a `[DebugMod]` line to
  `mods.ini`. **Only if the user says so** (ground rule 3).
- Online check: DebugMod links `winhttp` (`Mods/DebugMod/CMakeLists.txt:23`) and includes `<winhttp.h>`, but its
  source has no `WinHttp*` or `Internet*` calls.
- Its actor loop has no null check (`DebugMod.cpp:261-265`). That's upstream code, not ours. If it crashes, remove
  the `[DebugMod]` line.
- What to look for: on a standing NPC the red box covers feet to head. On a seated NPC, does the box get shorter, with
  its top at the seated head, or does it stay full height?

### Step 1: probe extension (Agent 1 builds, user tests)

Inside the existing game-thread frame update, only while the probe window is open, and only for the 15 nearest
actors the probe already lists:

- Read `m_mTransform` raw (as now). Call `CalculateBounds(min, max, 1, 0)` on the same spatial entity. Copy the floats
  into the snapshot. Check that every value is finite.
- Add to each actor row: bounds height (max z − min z), bounds top above feet (max z, local), and the two head
  candidates.
- Add two markers next to the existing "+" at the feet: "h" at foot + 1.65 m (fallback) and "b" at the bounds
  top-centre (candidate E, k = 0).
- Add the new numbers to the "Dump snapshot to log" output.
- No other new calls and no writes. `IsAlive` stays as it is.

### Test script for the user (offline, Paris or Sapienza)

1. Open the probe window near a standing NPC. Does "h" sit on the face? Does "b" sit on top of the head or just above
   it? Bounds height about 1.7-2.0.
2. Follow a walking NPC. Both markers stay on the head and don't jump around.
3. Find a seated NPC (cafe chairs, a bar, a bench). "h" floats above the head (expected, that's the fallback's
   weakness). **Key check:** does "b" drop to the seated head, and does the bounds height drop by 0.3 m or more?
4. Knock one NPC out, then look at the body. Note where "h" and "b" are.
5. Kill one NPC. Same.
6. If you see a crouching guard (combat, cover), note where the markers are. Optional, hard to set up.
7. Press "Dump snapshot to log" once with a seated NPC in the list and once with a standing one. Paste the
   `[AimAssist]` lines back to Agent 0.
8. Go back to the menu and load another mission: no crash.

What failure looks like:

| What you see | What it means |
|---|---|
| "b" stays at full height over a seated NPC | The box doesn't follow the pose. Candidate E is out, use the fallback. |
| "b" at the feet, at chest height, or far to one side | The bounds aren't in the space the code assumes, or the flags pick something else. E is out. |
| "b" jumps between frames, or the numbers are huge or not finite | Wrong vtable slot or garbage. E is out. |
| Crash when the window opens near NPCs | The `CalculateBounds` call. Remove it, E is out. |
| "h" off the head on standing NPCs by more than a head's height | The constant is off. Use the dump numbers to re-tune it. |

Pass for E: in steps 1-3, "b" stays within about 10 cm of the top of the head and the seated bounds height drops by
0.3 m or more.

## 5. Aim inputs (for whichever head point wins)

Not the aimbot spec, just what it will need:

- **Head point** P in world space, metres, Z up. Computed in the same game update as the camera read. It lags at most
  one update, because `m_mTransform` is read raw.
- **Camera:** position = `m_mTransform.Trans` of `GetCurrentCamera()`. Rows are right (X), up (Y), backward (Z).
  Forward = −ZAxis / |ZAxis| (probe report section 3, confirmed in-game: a point 10 m ahead projects to the screen
  centre).
- **Aim direction:** d = normalise(P − camera position).
- **Valid before use:** camera matrix finite with |ZAxis| > 1e-6, P finite, actor alive (and not pacified, if the user
  agrees), within the distance cap, snapshot fresh (play mode, less than 0.5 s old). For candidate E, also the bounds
  checks in section 3.

## 6. What I read, and what I couldn't verify

### Read (all read-only)

- Notes repo: `PROJECT.md`, `docs/reviews/actor-camera-probe-impl.md` (sections 3, 4, 9), `docs/specs/box-esp.md`,
  `docs/pattern-scan-head.md` (a pattern scan of the SDK's HEAD commit against the exe, nothing about bones or head
  positions).
- SDK headers: `Glacier/Enums.h` (BoneId_Enum, EAttachLocation, ERayDetailLevel, ZHM5Animator_EBoneAnimator,
  bone-attach entity enums, frame update priorities), `ZSpatialEntity.h`, `ZActor.h`, `ZHM5BaseCharacter.h`,
  `ZMorpheme.h`, `ZPhysics.h`, `ZHitman5.h` (ZHM5Animator, ZHitman5 fields), `ZLinkedEntity.h`, `ZGeomEntity.h`,
  `ZCollision.h`, `ZEntity.h` (ZEntityImpl vtable, QueryInterface), `IComponentInterface.h`, `TArray.h`,
  `Functions.h`, `Hooks.h`, `Globals.h`.
- Mods: `DebugMod.cpp` (bounds boxes and labels), `Clumsy.cpp` (ragdoll indices), `Player.cpp`
  (`UpdateWeaponRecoil`'s `charboneMap`, which it only blocks), `Editor` (`EntityManipulator.cpp`, `Editor.cpp`
  raycast, `DebugChannels.cpp` parent transform), `FreeCam.cpp` (raycast on NPCs), `Hitmen` (disabled in `MODS`),
  root `CMakeLists.txt` (`MODS` list).
- Git: `git log --all -S` for `GetBone`, `BoneId`, `HeadAttacher`, `HEAD_ATTACHER`, `BoneMatrix`, `BoneTransform`,
  `Skeleton`, `ZAnimatedActor`, `ZAnimationBoneData`, `m_pBoneData`, `ZRagdollHandler`, `CalculateBounds`, `GetAttach`,
  `ZBoneAttach`, `Bone`, `m_pMorphemeEntity`, `m_pRagdollHandler`, `m_pTransformChildren`, `m_vHalfSize`,
  `RayCastClosestHit`. `git show` of `7b9c0d6f`, `4b3f9536`, `df472b3d`, `532bce77`, `e8682e92`, `7bc85f80`,
  `aa893d25`. `git log -- ZSpatialEntity.h ZMorpheme.h ZHM5BaseCharacter.h ZCollision.h`. `git diff --stat
  a3e3621f master`.

### Read in source (facts)

- No SDK or mod code turns a bone id into a transform. `BoneId_Enum` has no user in C++.
- `CalculateBounds` is slot 32 (IComponentInterface 0-4, ZEntityImpl 5-19, ZSpatialEntity 20-44) and has been
  slot 32 since 2021. DebugMod and Editor treat its result as local space: both apply the entity's world matrix to it
  (`DebugMod.cpp:275-299`, `EntityManipulator.cpp:18-26`).
- DebugMod calls it on the render thread every frame for every activated actor when its box option is on. Our code
  should call it on the game thread anyway, like every other game read in the probe.
- The ragdoll bone indices in a Clumsy comment (head 11) don't match `BoneId_Enum` (HEAD 7).
- `ZAnimationBoneData`, `ZAnimatedActor`, `ZRagdollHandler`, `ZMorphemeNetworkInstance` are forward declarations only.

### Guesses (not proven)

- That `CalculateBounds` on an actor might follow the animated pose. Nothing in source says either way.
- That it might refresh a cached box (hinted by `m_bUpdateBoundsPending`).
- That include flag `1` means something like "include children"; DebugMod and Editor both pass `1, 0` without
  explaining it.
- That NPCs carry a head bone-attach child entity (candidate G).
- All the body-size numbers in section 2 (1.65 m, error sizes).
- That the actor root tilts when ragdolled.
- What Clumsy's ragdoll indices really number. Its commented-out loop runs `i < 117` (`Clumsy.cpp:159`), but the live
  code uses 128 and 157 for the hands, so even the ragdoll index range is unclear. One 2023 comment is thin evidence.

### Could not verify

- Any of this on 3.300.1.0 in the running game. Nothing was run.
- Slot 32's behaviour, side effects and thread safety inside the game.
- `IsPacified` (slot 12).
- The `ZHM5BaseCharacter` field offsets 0x68, 0x88, 0xC8. `m_sActorName` at 0x498 being right in-game suggests the
  base class has the right total size, but says nothing about the fields inside it.
- What `SBoneCollision::m_nBoneId` numbers mean.

## 7. Open questions for the user

1. Install DebugMod for Step 0 (no code, about a minute with a seated NPC), or skip straight to the probe extension?
2. Should the aimbot ignore knocked-out NPCs? Skipping them (with `IsPacified`) removes the fallback's worst case.
3. If the bounds don't follow the pose: ship the aimbot with the fallback (good on standing and walking NPCs, misses
   seated and crouched ones), or start a separate reverse-engineering task for real bone data? That one needs a
   disassembler and the game running, so it's outside what agents have been allowed to do so far.
