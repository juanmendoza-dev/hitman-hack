# Bone data research (HITMAN3.exe 3.300.1.0)

Static, read-only analysis of a copy of `HITMAN3.exe` at `C:\Users\superCookie\projects\hitman-aim\re-work\HITMAN3.exe`.
The SHA-256 `2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F` was checked on both the original and the copy.
Tools: Python `pefile` for the PE, RTTI and table parsing, and MSYS2 `objdump -M intel` for disassembly. REA/Ghidra
12.2 was opened on the copy, but its auto-analysis of the 28 MB `.text` had not finished by the time of writing, so
nothing below comes from Ghidra output. All three queued Ghidra requests later failed with `java.lang.OutOfMemoryError: Java heap space`. Retrying needs a larger `GHIDRA_HEADLESS_MAXMEM` and an MCP restart, so that is left for the user to decide. Scripts and the full disassembly listing are in `re-work\scripts\` and
`re-work\text.asm`.

All addresses are **RVAs** (add the module base). Confidence labels:
- `verified in code`: an instruction or data I quote shows it directly.
- `inferred`: follows from code I read, but one step is reasoning, not an instruction.
- `guess`: plausible, with no direct evidence.

## 1. Answer

**Partly.** This pass did not find a verified pointer chain from a `ZActor` to a **live, per-NPC animated** bone
buffer. What is verified: the transform format (32-byte quat+translation, parent-relative), the parent-walk routine
the game uses to build model-space bone transforms, the global bone-name table (`head` = 7, matching
`BoneId_Enum`), the name-to-ID lookup function, and the morpheme entity's bone-data pointer (`+0xE0`). The
character-to-morpheme link (`+0x88`) is header-only, and `+0xE0` very likely points at the rig resource (bind pose),
not the animated pose. Best lead for the live pose (verified chain, semantics inferred): morpheme entity `+0x150` →
network instance → `[+0x18]` → QV array `+0x110` (begin) / `+0x118` (end), with a busy flag at `+0x10C`. Overall confidence for "head position from memory" is **inferred, not verified**.

## 2. Pointer chain

| step | offset | type | evidence (RVA + instruction) | confidence |
|---|---|---|---|---|
| ZActor -> ZAnimatedActor | `+0x10B8` | `ZAnimatedActor*` (0x2C0 bytes) | `0x14FBCF cmp qword [rbx+0x10B8],0`; `0x14FC1D call 0x3B4490` (ctor, vtable `0x1DEF9E0` = RTTI `ZAnimatedActor`); `0x14FC27 mov [rbx+0x10B8],rax`; `0x14FC3C mov [rbx+0x10B8],0` if `[anim+0x50]==0` | offset **verified in code**. Created lazily and can be **null**. |
| ZAnimatedActor -> bones | - | - | The ctor at `0x3B4490` sets no bone/pose fields I could identify. It looks like an AI animation controller. | **dead end** (inferred) |
| ZHM5BaseCharacter -> ZRagdollHandler | `+0x68` | `ZRagdollHandler*` | `ActivateRagdoll` `0xFE050`: `mov rcx,[rbp+0x68]` then `call 0xE2A1C0` (a ragdoll-handler method next to `ApplyImpulseOnRagdoll` `0xE2A080`) | inferred (I did not trace that `rbp` = this) |
| ZHM5BaseCharacter -> morpheme entity | `+0x88` (ZEntityRef) / `+0x90` (interface ptr) | `TEntityRef<IMorphemeEntity>` | **Not found in code.** I searched the whole .text for `[x+0x90]`→`[r+0x58]` / `[r-0x88]` and `[x+0x88]`→`[r+0xD8]`: no hits. Access is probably through vtable calls. | header only, **unverified** |
| ZMorphemeEntity subobjects | IMorphemeEntity `+0x88`, IBoneAnimator `+0x90` | - | RTTI complete-object locators for `.?AVZMorphemeEntity@@`: vtables `0x1F3EBB8` (offset 0x88) and `0x1F3EB88` (offset 0x90); primary vtable `0x1F3EC80` | **verified in code** (RTTI data) |
| ZMorphemeEntity -> bone data | `+0xE0` (`m_BoneAnimatorInfo.m_pBoneData`) | `ZAnimationBoneData*` (RTTI vtable `0x1F12268`) | IBoneAnimator slot 4 `0xFE5510`: `movups [rcx+0x50],xmm0`... copies 0x48 bytes into this+0x50 (this = base+0x90 → base+0xE0). Slot 1 `0xFE4FF1`: `mov rax,[rcx+0x50]`, then uses it as bone data. | **verified in code** |
| ZMorphemeEntity -> network instance | `+0x150` | `ZMorphemeNetworkInstance*` (RTTI vtable `0x1F37370`) | IMorphemeEntity slot 6 (`0x1F3EBB8+0x30` → `0xFE46A0`): `mov rax,[rcx+0xC8]; ret` (this = base+0x88 → base+0x150). The animator calls it at `0xFE50A7..0xFE50AF`: `mov rax,[rsi-8]; lea rcx,[rsi-8]; call [rax+0x30]`. Also `0xFE5478 mov rcx,[rcx+0xC0]` from the 0x90 subobject. | **verified in code** |
| network instance -> live pose (lead) | `[net+0x18]` = X; X`+0x10C` busy flag (spins while ==1); X`+0x110`/`+0x118` = begin/end of a 32-byte QV array; X`+0x120`/`+0x128` = a second array | `0xFE50BE mov rcx,[rax+0x18]`; `0xFE50C2..0xFE50CB` spin; `0xFE50CD/0xFE50D4` begin/end, `sar rax,5`; `0xFE5225..0xFE527B` copies element `[count]`; `0xFE529B/0xFE52AF` `+0x120/+0x128` → `0xFBA1D0` | offsets **verified in code**. That this is the **current animated local pose, per NPC** is **inferred** (each NPC has its own morpheme entity, and this is what the animator copies into the output pose). |
| ZAnimationBoneData -> pose | `+0xA0` (pose object A), `+0xC0` (pose object B) | `ZAnimationBonePose` (RTTI vtable `0x1F122E8`) | ctor `0xE731C0`: rig object at `+0x68` (vtable `0x1F12108` = `ZAnimationRig`), pose vtables written at rig+0x38 and rig+0x58 | **verified in code** |
| pose -> transforms | pose `+0x08` = `QV*`, pose `+0x10` = `uint32 count`, pose `+0x19` = byte flag | 32-byte entries | `0xFE5020..0xFE506D`: `mov rdx,[rdx+0xA8]` (src transforms), `mov r8d,[rdi+0xB0]` (count), `shl r8,5`, memcpy, then copies entry `[count]` too | **verified in code** |

**What `ZAnimationBoneData` is:** probably the **rig resource** (bind pose plus hierarchy), not a per-NPC live
pose (`inferred`). Reasons: a `ZAnimationBoneDataInstaller` class exists (resource installers), the ctor stores a
resource id at `+0x1B0`, and the animator at `0xFE4FD0` treats it as a *source*. It copies the bone data's pose into a
**caller-supplied output pose** (`r8`), or, when the morpheme network is running, copies the network's output
(`[net+0x18]` → `+0x110/+0x118` begin/end, 32-byte stride) into that output. The live per-NPC pose is that output
buffer. **I did not find who owns it.** That output buffer is not needed if the network buffer above can be read directly
(inferred).

## 3. Bone array layout

| item | value | evidence | confidence |
|---|---|---|---|
| element | 32 bytes: `float4 rot` (quaternion x,y,z,w) at +0x00, `float4 pos` (x,y,z,pad) at +0x10 | `0xE70320`: `shl rcx,5` index, two `movups` of 16 bytes; `shufps xmm0,xmm1,0xFF` takes lane 3 as the quaternion scalar (w); translation added from `[rdi+0x10]` | **verified in code** |
| space | **parent-relative (local)** for the post-processor pose. Model space = walk parents up to, but excluding, bone 0. | `0xE70320 BoneModelSpace(out, TArrayRef<QV>* pose, int bone, TArrayRef<int>* parent)`: `out = pose[bone]`; `while ((p = parent[bone]) != 0) { out.rot = pose[p].rot * out.rot; out.pos = rotate(pose[p].rot, out.pos) + pose[p].pos; }`, then normalize rot | **verified in code** (for that pose) |
| result frame | relative to bone 0 (`ground`), not world. Bone 0 is the character root. To get world, multiply by the root transform. Whether that is the entity's `m_mTransform` or bone 0's own QV first is **unknown**. | loop stops at parent 0 | inferred |
| parent table | `int32` per bone, 0 = stop | `0xE70359 mov ecx,[rax+r10*4]` | verified in code |
| count | `uint32` at pose+0x10. The buffer also holds an extra entry at index `count` (copied separately). | `0xFE5038..0xFE506D` | verified in code; meaning of the extra entry is a **guess** (trajectory/root delta) |
| scale | none in the QV (no scale lane used) | `0xE70320` | inferred |
| buffering / threading | The morpheme network output is read after a spin-wait `while ([x+0x10C]==1)`, so another thread writes it | `0xFE50C2 mov eax,[rcx+0x10C]; cmp eax,1; je` (loop) | spin **verified**. "Worker thread writes, double buffer" is **inferred**. Which buffer a game-thread read should use: **unknown** |

## 4. Bone index table

**Global bone IDs.** Name table A at `0x1CDD600` (144 `char*`) is registered in order into the global bone registry
(`ZGlobalBoneRegistry`, singleton at **`0x316C5E0`**) by the ctor loop at `0xE70F48`:
`lea rbx,[0x1CDD600]; mov [r15+0xB8],0; mov edi,0x90; loop: call 0xE71570(reg, name)`. The registry hashes
lower-cased names with FNV-1a (`0x811C9DC5` / `0x1000193`). Table A order equals `BoneId_Enum` in the SDK exactly
(0 ground ... 7 head ... 140 head_attacher, 143 pistol_holster_attacher). All 144 entries were diffed by script; the only
differences are naming style (e.g. `luparmtwist` = `LEFT_UPPER_ARM_TWIST`, `fa_jaw` = `JAW`). **Verified in data.** "ID == table index"
is **inferred**: the counter at `+0xB8` starts at 0, and I did not read the line that assigns the ID.

| bone | global ID (table A / `BoneId_Enum`) |
|---|---|
| ground | 0 |
| pelvis | 1 |
| spine / spine1 / spine2 | 2 / 3 / 4 |
| neck / neck1 | 5 / 6 |
| **head** | **7** |
| l_thigh / r_thigh | 8 / 16 |
| l_calf / r_calf (knees) | 12 / 20 |
| l_foot / r_foot | 13 / 21 |
| l_clavicle / r_clavicle | 24 / 49 |
| l_upperarm / r_upperarm (shoulders) | 25 / 50 |
| l_forearm / r_forearm (elbows) | 29 / 54 |
| l_hand / r_hand | 33 / 58 |
| fa_jaw, fa_left_eye, fa_right_eye | 90, 85, 87 |
| head_attacher | 140 |

**Global ID is not the same as the array index (unresolved).** The bone array in section 3 is indexed by **rig bone
index**, not global ID. Evidence that a mapping exists: the SDK hook signature `UpdateWeaponRecoil(..., THashMap<int32,int32>
charboneMap, TArrayRef<int32> hierarchy)` (`0x312D70`), and that function indexes `[rsi+rax*4+0xB0]` and then
`[rdx+rcx*4]` before calling `0xE70320` (inferred: global → rig remap). **I did not find where an NPC's rig stores
this map.** So the index for head in the live array is **unknown**. 7 is the ID to look up, not the index.

**Runtime name → ID:** `GetBoneID` at `0xE71000`, `int32 (ZGlobalBoneRegistry* reg /*0x316C5E0*/, const ZString* name)`.
It takes a lock at reg+8, looks up the hash map at reg+0x58 and returns `entry+0x10` or `-1`
(**verified in code**). A `char*` overload is at `0xE71070` (same lock, hashes the C string directly). **It takes a
lock** (`call [0x1B65518]` at reg+8, probably `EnterCriticalSection`: inferred), so it is a game call, not a plain
read. Resolve IDs once at load, not per frame. `ZActorBoneAttachEntity` calls it exactly this way (`0x50F716..0x50F726`), then passes the ID to
a vfunc on the actor (`[vtbl+0x3A8]`, detach `+0x3B0`). So an actor can resolve a **global ID** internally, which
means the remap exists somewhere behind that vfunc (`inferred`).

**Ragdoll index (`head = 11`)**: `ApplyImpulseOnRagdoll` (`0xE2A080`) maps `boneIndex` through a table at
`[[handler+0xA8]+0x68]+0x58` (8-byte entries, first dword = body index, `-1` → nearest-body search `0x10CC620`).
So it is a bone-to-body remap, and `11` is a bone index in that table's space, **not** global ID 11 (= lthightwist2)
in any proven sense. Second name table B at `0x1CDDA80` (ground, pelvis, l_thigh, l_calf, l_foot, r_thigh, r_calf,
r_foot, spine, l_upperarm, l_forearm, l_hand, r_upperarm, r_forearm, r_hand, **head = 15**, ...) is used at
`0xE75631`. Its purpose is **unknown** (possibly a reduced or ragdoll set: guess). Not found: any index where head =
11.

## 5. Read recipe (pseudocode, untested)

No complete recipe yet, because the live-pose owner is unknown. This is the part that is safe to write today:
resolving IDs and composing transforms once a live `pose` + `parent` pair is found.

```
// UNTESTED, inferred. Do not ship.
int headId = GetBoneID(&g_BoneRegistry /*base+0x316C5E0*/, ZString("head"));   // expect 7; -1 = fail
// MISSING: rigIndex = remap(headId) for this NPC; pose = live QV array; parent = int32 array; count
if (!pose || rigIndex < 0 || rigIndex >= count) skip;
QV m = pose[rigIndex];
for (int p = parent[rigIndex]; p != 0; p = parent[p]) {   // same loop as game 0xE70320
    if (p < 0 || p >= count) { skip; }                     // guard against garbage
    m.pos = rotate(pose[p].rot, m.pos) + pose[p].pos;
    m.rot = pose[p].rot * m.rot;
}
if (!isfinite(m.pos)) skip;
world = rootWorld * m.pos;    // rootWorld: actor m_mTransform (inferred, maybe also pose[0], probe both)
```

## 6. Update survival

All patterns below are unique in this exe (checked by a full-file byte search). Fragile parts are marked.

| anchor | RVA | bytes | proves |
|---|---|---|---|
| GetBoneID | 0xE71000 | `48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 40 48 8D 59 08 48 8B F9 48 8B` | name→ID function |
| RegisterBone | 0xE71570 | `48 8B C4 48 89 48 08 53 57 48 83 EC 78 48 89 68 20 48 8D 59 08 48 89 70` | registry layout |
| registry init loop | 0xE70F48 | `48 8D 1D ?? ?? ?? ?? 45 89 AF B8 00 00 00 BF 90 00 00 00` | rel32 → table A, count 0x90. The registry global comes from the 46 `lea rcx,[rip+X]` refs before calls to GetBoneID (e.g. `0x50F71A`) |
| BoneModelSpace | 0xE70320 | `48 89 5C 24 18 4C 89 74 24 20 41 57 48 83 EC 30 48 8B 02 48 8B D9 4D 63` | QV layout, parent walk |
| IBoneAnimator::SetInfo | 0xFE5510 | `48 89 5C 24 08 57 48 83 EC 20 0F 10 02 48 8B D9 0F 11 41 50` | `+0x50` from the 0x90 subobject → `+0xE0` |
| pose copy | 0xFE5020 | `45 8B 40 10 48 8B 92 A8 00 00 00 48 8B 4B 08 49 C1 E0 05 E8` | pose `+0x8/+0x10`, bone data `+0xA8/+0xB0` (offsets are in the bytes, so they change on a layout shift) |
| ZActor `+0x10B8` | 0x14FBCF | `48 83 BB B8 10 00 00 00 0F 85 ?? ?? ?? ?? F6 83` | ZAnimatedActor offset |
| ZAnimatedActor ctor | 0x3B4490 | `48 89 5C 24 10 48 89 74 24 18 57 48 83 EC 20 48 C7 41 10 01 00 00 00` | |

RTTI names (`.?AVZMorphemeEntity@@`, `.?AVZAnimationBoneData@@`, `.?AVZAnimationBonePose@@`,
`.?AVZGlobalBoneRegistry@@`) re-locate the vtables after an update with no patterns. The scan script is
`re-work\scripts\scan.py`. Fragile: every struct offset (`+0x88`, `+0xE0`, `+0xA0`, `+0x10B8`), because the SDK shows
a +8 shift in 3.280.

## 7. Risks and unknowns

1. **Main gap: the live per-NPC pose owner.** `IBoneAnimator` slot 1 (`0xFE4FD0`) writes the animated pose into an
   output pose object passed in `r8`. Next step: find the caller (a virtual call through the vtable at `0x1F3EB88+8`),
   most likely the character's skinned-mesh or linked entity (`ZHM5BaseCharacter+0xC8` `m_pGeomLinkedEntityInterface`
   is the lead) or a `ZRenderPrimitiveMeshBone` / `ZRenderBonesPool` object. This needs Ghidra xrefs or a decompile,
   which did not finish in this session.
2. **Global ID → rig index remap** for NPC rigs is not located. Lead: the actor vfunc at `[vtbl+0x3A8]` that
   `ZActorBoneAttachEntity` calls with a global ID.
3. Threading: the morpheme output is written by another thread (spin-wait seen). A game-thread read of a buffer it
   is writing can tear.
4. `ZHM5BaseCharacter+0x88` is unverified in 3.300.1.0.

**Probe the user could run once 1 and 2 are found** (not now): for one standing NPC, print the global ID for "head"
(expect 7), the rig index, the count, and the composed head position minus the foot position. Correct result: head
z about +1.55..1.75 m above the feet when standing, about +1.1..1.3 m when seated. Failure: zeros, NaN, values
over 1e4, or the same value for every bone.

**Self-checking probe for the static chain** (read-only, game thread, each line passes or fails on its own; RVAs
from this exe):
```
iface = *(void**)(actor + 0x90);       check *(uintptr*)iface == base + 0x1F3EBB8   // IMorphemeEntity vtable
ent   = iface - 0x88;                  check *(uintptr*)ent   == base + 0x1F3EC80   // ZMorphemeEntity primary vtable
                                       check *(uintptr*)(actor + 0x88) - 8 == ent   // ZEntityRef m_pObj = base+8 (SDK rule)
net   = *(void**)(ent + 0x150);        check *(uintptr*)net   == base + 0x1F37370   // ZMorphemeNetworkInstance
bd    = *(void**)(ent + 0xE0);         check *(uintptr*)bd    == base + 0x1F12268   // ZAnimationBoneData
X     = *(void**)(net + 0x18);         print *(int*)(X+0x10C); n = (*(X+0x118) - *(X+0x110)) / 32
print n and *(uint32*)(bd+0xB0)        // expect equal-ish bone counts, ~100-200
```
If `*(int*)(X+0x10C) == 1`, skip the frame (another thread is writing; the torn-read guard is inferred). Then print
QV `[i]` for small i on one NPC across a few frames: rotations should be unit quaternions, translations small
(< 1 m) because they are parent-relative.

**Probe that is safe now** (read-only, from a game-thread SDK callback): call `GetBoneID(base+0x316C5E0, "head")` and
print the result. Expect `7`, and `-1` for a junk name. This calls game code and takes the registry lock: do it once,
not per frame. That confirms the registry address and the enum mapping.

## 8. What I did not verify

- Any Ghidra decompile or xref (analysis did not finish). Everything above is from raw disassembly and data.
- The owner of the live animated pose, and its threading or buffering.
- The global-ID → rig-index map for NPCs; therefore the live array index of the head.
- `ZHM5BaseCharacter+0x88` morpheme `TEntityRef` in this version.
- That registry IDs equal table-A order (only the loop order and a zeroed counter are seen).
- That `ZAnimationBoneData` is the rig resource (inferred).
- The meaning of the extra transform at index `count`, and of name table B.
- Behaviour for dead, ragdolled, culled or far-away NPCs (Q4): not reached.
- Note on the vtable dump at `0x1F12108`: `ZAnimationRig`'s vtable has one slot. The entries from `0x1F12128` on are
  `ZGlobalBoneRegistry` (its dtor frees 0x200C8 bytes, `0xE70F90`).
- Only 12 of the 51 call sites of `0xE70320` were looked at (all in the hero post-processor `0x312000-0x318000`).
  The rest may include a generic NPC bone-position user, and a generic one would answer gaps 1 and 2.
- Q4 (threading, null and stale cases) was only partly answered: `ZActor+0x10B8` can be null (verified). The busy flag
  exists (verified). Thread ownership of the morpheme update was not traced.
- Q6 (seated pose): not reached. Morpheme output is the animated local pose, so composing it would show seated
  heads lower (inferred). That depends on gap 1.
