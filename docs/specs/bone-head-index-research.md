# Bone research pass 2: head index, parent table, root frame (HITMAN3.exe 3.300.1.0)

Follows [bone-data-research.md](bone-data-research.md) (pass 1). Pass 1 results are not repeated here.
Static, read-only analysis of the copy `C:\Users\superCookie\projects\hitman-aim\re-work\HITMAN3.exe`. The SHA-256
`2856380E…4F8F` was checked on both the original and the copy on 2026-12-17. Tools: `objdump -M intel` listing
(`re-work\text.asm`), Python `pefile`, plus new scripts in `re-work\scripts2\`:

- `asmat.py`: disassembly at an RVA.
- `rtti.py`: vtable lookup by RTTI name or slot.
- `sse_emu.py`: emulates the game's quaternion SSE code and compares it with textbook formulas.

Ghidra/REA was not used.

All addresses are RVAs. Labels:
- `verified in code`: an instruction quoted here shows it.
- `verified in data`: the in-game log or exe data shows it.
- `inferred`: one step of reasoning beyond the code.
- `guess`: plausible, no direct evidence.

## 1. Answer

1. **Head index:** per NPC, `headIdx = map[7]`. The map is the `THashMap<int32,int32>` (global bone ID → rig index) at `ZAnimationBoneData + 0x128`, and the bone data is at `ZMorphemeEntity + 0xE0`. The game itself caches head, both hands and both feet this way (`0x10FD0B0`). *Verified in code.* The two logged NPCs have different rigs, so a fixed index is wrong (*verified in data*).
2. **Parent table:** `int32[]` with begin at `bd+0x78` and end at `bd+0x80`, indexed by rig index. The walk stops when `parent <= 0`. *Verified in code* (`0xFE52DE`, `0x10FD8F8`, `0xE6FF10/0xE6FFAF`).
3. **Root frame:**
   - The game's generic bone-to-world routine (`0xE6FEA0`) multiplies the model-space bone by the `SMatrix43 m_mTransform` (`+0x20`) of the character's `ZLinkedEntity`. That is the same object whose `+0x238` is the bone data. It uses row vectors: `world = x*XAxis + y*YAxis + z*ZAxis + Trans`. *Verified in code.*
   - That this matrix equals the actor's own `m_mTransform` (the aimbot's foot) is *inferred*. Probe v2 decides it.
4. **Confidence:** the layout and math are verified in code. Nothing in this pass has run in-game yet. The quaternion convention **differs from pass 1 section 5**: the game rotates by the **conjugate**. See section 4. This supersedes pass 1's pseudocode.
5. **Biggest gap:**
   - Whether the actor `m_mTransform` is the right frame. If not, the `ZLinkedEntity` path is needed, and its offset from `ZActor` is unverified.
   - Torn reads of the network buffer (another thread writes it).

## 2. Chain and layout table

`bd` = `ZAnimationBoneData*` = `[ZMorphemeEntity + 0xE0]` (pass 1, verified in game). `rig` = `bd + 0x68` (`ZAnimationRig` subobject, pass 1).

| step | offset | type | evidence (RVA: instruction) | confidence |
|---|---|---|---|---|
| bone count | `bd+0xB0` | `uint32` | pass 1, `0xFE5112 mov r8d,[rdi+0xb0]`. In game: 231 = network n on both NPCs | verified in code + data |
| parent table begin / end | `bd+0x78` / `bd+0x80` (= rig `+0x10/+0x18`) | `int32*` (plain pointers, no inline flag) | Animator post-process params: `0xFE52C3 mov r9,[rsi+0x50]` (rsi = IBoneAnimator subobject = entity+0x90, so r9 = entity+0xE0 = bd); `0xFE52DE mov rdx,[r9+0x78]`; `0xFE52E2 mov r8,[r9+0x80]`, stored as params `+0x70/+0x78` (the `TArrayRef<int32> hierarchy` the hero post-processor passes to `BoneModelSpace`). Collision code: `0x10FD8F8 mov rcx,[rax+0x78]; mov edx,[rcx+r10*4]` (parent of bone i). Ctor `0xE7321C/0xE73220` zeroes them | **verified in code** |
| parent walk stop | `parent <= 0` | | `0xE6FF10 mov eax,[rax+rdx*4]; test eax,eax; jle`; `0xE6FFAF mov eax,[rax+rdi*4]; test eax,eax; jg loop`. Pass 1's `0xE70320` stops at `== 0` only | verified in code |
| global→rig map | `bd+0x128` | `THashMap<int32,int32>` | `0xFE5314 lea rax,[r9+0x128]` → params `+0x80` (the `charBoneMap` arg of `UpdateWeaponRecoil`, read at `0x31131D mov r8,[rsi+0x80]`). `0x10FD0B0`: `cmp dword [rdx+0x128],0`, `div dword [r9+0x130]`, `mov rax,[r9+0x138]`, `mov r8,[r9+0x140]` | **verified in code** |
| map: element count | map `+0x00` | `uint32` | `0x10FD0BA cmp dword [rdx+0x128],0; jbe miss` | verified in code |
| map: free head (?) | map `+0x04` | `int32`, ctor sets -1 | `0xE732A8 mov dword [rax+0xc4],-1` (rig+0xC4 = bd+0x12C) | meaning inferred, not needed |
| map: bucket count | map `+0x08` | `uint32` | `0x10FD0CD div dword [r9+0x130]` | verified in code |
| map: buckets | map `+0x10` | `uint32*`, `0xFFFFFFFF` = empty | `0x10FD0D4 mov rax,[r9+0x138]; mov edx,[rax+rdx*4]; cmp edx,-1` | verified in code |
| map: nodes | map `+0x18` | 12-byte nodes `{u32 next; i32 key; i32 value}` | `0x10FD0F2 lea rcx,[rax+rax*2]; cmp [r8+rcx*4+4],7` (key at +4, stride 12); `0x10FD106 mov edx,[rax]` (next at +0); `0x10FD2B0 add rax,8` then `0x10FD10F mov eax,[rax]` (value at +8) | verified in code |
| map hash | `FNV-1a 32` over the 4 little-endian bytes of the key, bucket = `hash % bucketCount` | | Inlined constants: key 4 → `0x0AE4F8D1` (`0xE6FA2A`), 5 → `0xBAB8B9C0`, 13 → `0x3C1AB248`, 21 → `0xBD7CAAD0`, 7 → `0x5B1137E2` (`0x10FD0C8`). All five match FNV-1a(offset `0x811C9DC5`, prime `0x1000193`) by script. `div` leaves the remainder in edx | verified in code + script |
| map value = index into the pose array | | | `UpdateWeaponRecoil`: value from the map (`0x31308D mov r10d,[rax+4]`, rax = node+4) goes to `BoneModelSpace` as the bone index (`0x312E6D mov r8d,r10d; call 0xE70320`). `0x10FD3D0` compares the cached values with `parent[i]` entries (`0x10FD8FC..0x10FD927`) | verified in code |
| network array = same index space | | | `0xFE5144 cmp ecx,eax` (output count vs network n), then `0xFE521C` memcpy(`out.QV`, `[X+0x110]`, count*32), no remap | verified in code |
| rig→global array | `bd+0xF8` | TArray of `int32`. Bit 62 of `[bd+0x108]` set means the data is inline at `bd+0xF8`, otherwise data = `[bd+0xF8]` | `0x10FD9EC call [rax+0x358]` (→ bd); `0x10FD9F2 add rax,0xf8; mov rcx,[rax+0x10]; shr rcx,0x3e; test cl,1; jne inline; mov rax,[rax]`; `0x10FDA08 mov edx,[rax+r15*4]` → `GetBoneInfo(0x316C5E0, id)` `0xE71AA0`. Ctor `0xE73277 mov [rax+0xa0],0x4000000000000000` | offsets verified in code; "value is the global ID" is inferred (it is passed to the global registry) |
| second map | `bd+0x40..+0x58` | another hash-map-shaped struct (ctor `0xE73200 mov dword [rcx+0x44],-1`) | not followed | unknown |
| `ZLinkedEntity` → bone data | `+0x238` | `ZAnimationBoneData*` | vtable `0x1F5DB58` slot `0x358` = `0x11CC200 mov rax,[rcx+0x238]; ret` | verified in code |
| `ZLinkedEntity` → output pose | `+0x228` | pose (`+0x8` QV*, `+0x10` count), valid if `byte[+0x314] & 1` and count ≠ 0 | slot `0x368` = `0x11CC340` | verified in code |
| world frame for bones | `m_mTransform` at `+0x20` of the same `ZLinkedEntity` (packed `SMatrix43`: X `+0x20`, Y `+0x2C`, Z `+0x38`, Trans `+0x44`) | | `0x10FDA21 test dword [r14+0x6c],0x80000` (SDK `m_bWorldTransformDirty`, bit 19), `call 0xF47F90` if dirty, then `movups xmm2,[r14+0x20]` / `[r14+0x30]` / `[r14+0x40]` unpacked into 4 rows (w of row 3 from const `0x1D4DB90`), passed as the 5th arg of `0xE6FEA0` | verified in code (the r14 type is inferred `ZLinkedEntity`; see section 7) |

How `r14` is known to be a `ZLinkedEntity`:
- `0x10FD3D0` is `ZCollisionManager` vtable `0x1F55810` slot 24.
- `r14 = QueryInterface(entity, typeid@0x4635568)` (`0x10FD461 call 0xF19A30`).
- The only RTTI classes whose vtables have valid code through slot `0x380` are Scaleform, menu, physics, `ZLinkedEntity` and `ZLinkedProxyEntity` (scan of all RTTI vtables).
- `ZLinkedEntity`'s slots `0x358/0x368` are exactly the bone data and pose getters.

So r14 is `ZLinkedEntity` or `ZLinkedProxyEntity`: *inferred*, but strong.

### Leads from the brief, status

- `UpdateWeaponRecoil` `charBoneMap`: **answered**. It is `&bd->map` (`bd+0x128`), built by `ZMorphemeEntity`'s animator for every character (`0xFE5314`). Post-processors register through `IMorphemeEntity` slot `0xA0` (`0xFE4640`, list at entity `+0xC0`). The hero post-processor does it at `0x310E7A`.
- `ZActorBoneAttachEntity` `[vtbl+0x3A8]`: **not followed**. Superseded by the map above.
- 51 callers of `BoneModelSpace`: not needed. The generic consumer found is `0xE6FEA0` (bone world matrix), called from `ZCollisionManager` with no hero dependency.

## 3. Head index procedure (once per NPC per frame, nothing kept across frames)

```
// All reads go through the probe's IsReadable/SEH helper. Any failure: skip this NPC this frame.
// Never call the game's own lookup 0x10FD0B0: on a miss it null-derefs (0x10FD10D xor eax,eax; mov eax,[rax]).
uint32 Fnv1a32(int32 key) {
    uint32 h = 0x811C9DC5;
    for (int b = 0; b < 4; ++b) { h ^= (key >> (8*b)) & 0xFF; h *= 0x01000193; }
    return h;
}

int32 RigIndexOf(uintptr bd, int32 globalId, uint32 n /* bone count */) {
    uintptr map = bd + 0x128;
    uint32 count   = read<uint32>(map + 0x00);
    uint32 nb      = read<uint32>(map + 0x08);
    uintptr bucket = read<uintptr>(map + 0x10);
    uintptr nodes  = read<uintptr>(map + 0x18);
    if (count == 0 || count > 4096 || nb == 0 || nb > 65536 || !bucket || !nodes) return -1;
    uint32 i = read<uint32>(bucket + 4 * (Fnv1a32(globalId) % nb));
    for (int steps = 0; i != 0xFFFFFFFF; ++steps) {
        if (steps > 64 || i > 65536) return -1;          // chain sanity
        uintptr node = nodes + 12ull * i;
        if (read<int32>(node + 4) == globalId) {
            int32 v = read<int32>(node + 8);
            return (v > 0 && v < (int32)n) ? v : -1;     // 0 is the root, never a real joint
        }
        i = read<uint32>(node + 0);
    }
    return -1;
}

// Per NPC:
bd = [ent + 0xE0]; check vtable == base + 0x1F12268
n  = read<uint32>(bd + 0xB0); require 20 <= n <= 400 and n == network array count (pass 1 step 7)
pBeg = [bd + 0x78]; pEnd = [bd + 0x80]; require (pEnd - pBeg) >= 4*n     // exact size unverified (the pose has an extra entry at n)
headIdx = RigIndexOf(bd, 7, n)         // 7 = "head" (GetBoneID verified in game)
```

Global IDs the game itself caches (`0x10FD0B0`): head 7, r_hand 58 (`0x3A`), l_hand 33 (`0x21`), r_foot 21 (`0x15`),
l_foot 13 (`0xD`). For a skeleton also use pelvis 1, neck 5, l/r_upperarm 25/50, l/r_forearm 29/54, l/r_thigh 8/16,
l/r_calf 12/20 (pass 1 table).

The map lives in the bone data, which differs per NPC rig (NPC 1 bd `0x199687F40`, NPC 2 `0x1839F3B90` in the log).
So the same code works for every rig. Caching across frames is not needed; the lookup is a few reads.

## 4. Composition recipe

The conventions below come from emulating the game's own instructions (`re-work\scripts2\sse_emu.py`, with
constants read from the exe), not from reading them by eye:

- **QV entry:** `rot = (x, y, z, w)` at +0x00, `pos = (x, y, z, pad)` at +0x10. Pad is not 1: the log shows 1.0 and 2.0. Ignore it.
- **Quaternion product** `0x7B4A0(out, a=rdx, b=r8)` = textbook Hamilton `a ⊗ b` (matches on random inputs; `b ⊗ a` does not).
- **Rotate step** (`0xE6FF4D..0xE6FFA1`): `t' = rotate(conj(qp), t) + tp`, where `rotate(q, v) = q·v·q*` (Hamilton).
  Rotating by `qp` itself does **not** match. Equivalent literal form, as the game computes it:
  `c = 2*cross(t, qp.xyz); t' = t + qp.w*c + cross(c, qp.xyz) + tp`.
- **Rotation update:** `rot' = cur ⊗ parent` (`0xE6FF32 lea rdx,[rsp+0x30]` = cur, `0xE6FF43 mov r8,rbx` = parent).
- **QV → matrix** (`0x90E30`): rows `i` = `rotate(conj(q), e_i)`, row 3 = pos. That is a row-vector matrix
  (`v_row * M`). It agrees with the rotate step. Verified by the same emulation.
- **Bone matrix × world** (`0xE6FFD4..0xE700C3`): `out.row_i = B.row_i.x*W0 + B.row_i.y*W1 + B.row_i.z*W2`, plus `W3` for
  row 3 only (`0xE70097 addps xmm2,xmm5`). So `world = W * bone` in row-vector form.
- **Root:** the walk excludes bone 0. Bone 0 is identity `(0,0,0,-1)` in both dumps. `w = -1` is the same rotation as `+1`.
- **Units/axes:** meters. z up is *inferred*: the pelvis local pos is `(0.05, 0.02, 0.94)` on standing NPC 1, and the
  world foot z matches the floor. Handedness is not needed: the recipe copies the game's arithmetic.

```
// pose = network array (pass 1 chain, X+0x110), n entries; parent = int32[n] at [bd+0x78]
float3 Rot(float4 q, float3 v) {            // = rotate(conj(q), v), as the game does it
    float3 u = q.xyz;
    float3 c = 2 * cross(v, u);
    return v + q.w * c + cross(c, u);
}
bool BoneModelPos(int idx, out float3 p) {
    if (idx <= 0 || idx >= n) return false;
    p = pose[idx].pos.xyz;
    int cur = idx;
    for (int depth = 0; ; ++depth) {
        int par = parent[cur];
        if (par <= 0) break;                    // 0xE6FF15 / 0xE6FFB4
        if (par >= n || depth > n) return false;   // garbage / cycle guard
        p = Rot(pose[par].rot, p) + pose[par].pos.xyz;
        cur = par;
    }
    return all finite(p) && |p| < 10;          // model space: a character is < 3 m
}
// World (W = SMatrix43 of the NPC: actor m_mTransform, inferred; ZLinkedEntity's is the verified one)
float3 world = p.x * W.XAxis + p.y * W.YAxis + p.z * W.ZAxis + W.Trans;
```

Rotation accumulation is not needed for positions. If a later feature needs bone orientation:
`rot = pose[idx].rot; for each parent: rot = rot ⊗ pose[par].rot`.

## 5. Probe v2 spec (read-only, extends `Mods/BoneProbe`)

Keep every pass 1 step and its guards (vtable checks, IsReadable + SEH, busy/torn re-check). Add a "Dump v2" button.
Print for the selected NPC, one line each, PASS/FAIL:

| # | line | PASS when | FAIL signs |
|---|---|---|---|
| 1 | `bd`, `n=[bd+0xB0]`, network n | `n == network n`, 20..400 | mismatch |
| 2 | parent table: `beg`, `end`, `(end-beg)/4` | `>= n` (print whether it is `== n` or `n+1`, as information) | `< n`, null |
| 3 | parent sanity: `parent[0]`, count with `parent[i] < i`, count of `parent[i] <= 0` for `i>0`, any `>= n`, any cycle (walk ≤ n steps) | `parent[0] <= 0`, every `parent[i]` in `[-1, n)`, no cycles. Print the raw `parent[1..12]` too | values ≥ n, cycles, all equal |
| 4 | map header: `count`, `nb`, `buckets`, `nodes` | `count` in 1..4096, `nb > 0`, both pointers readable | zeros |
| 5 | `headIdx = RigIndexOf(bd,7)` plus the same for IDs 1, 5, 13, 21, 33, 58, 25, 50, 29, 54, 8, 16, 12, 20 | head in `1..n-1`, all distinct | -1, duplicates |
| 6 | cross-check: `rig2global[headIdx]` from `bd+0xF8` (inline bit 62 of `[bd+0x108]`) | `== 7` | anything else (then trust neither). Same index space: the game indexes it with `r15`, and `0x10FD967 mov r15d,edi` is the bone passed to `0xE6FEA0` |
| 7 | parent chain of head: print the indices from head up to the root | reaches `map[1]` (pelvis) after a few steps | never reaches pelvis |
| 8 | model-space head `p` with the conj recipe (PASS/FAIL), and with plain `rotate(q,v)` (information only) | conj: `p.z` 1.4..1.8 standing, 0.9..1.4 seated | NaN, > 1e4, conj head below pelvis |
| 9 | world head with actor `m_mTransform`, and `head.z - foot.z` (foot = `Trans`) | 1.55..1.75 m standing, 1.1..1.3 m seated, and horizontal distance from the foot < 0.6 m | > 2.2 m, < 0.3 m |
| 10 | same world position for pelvis, both hands, both feet, both shoulders, both knees | feet z ≈ foot.z ± 0.15, hands between feet and head, left/right mirror about the body | all bones equal, anything outside a 2.5 m box |
| 10b | convention check: shoulders, knees and feet in the NPC's local frame (model space), computed both ways. Print the left/right mirror error for each | conj: shoulder/knee pairs at about the same height and mirrored across the body | report the plain result's error as information. Height alone can't tell the conventions apart: on NPC 1's pelvis (w = 0.058, about 173°) the two give axes only 9 to 13° apart (checked in Python) |
| 11 | repeat 8 to 10 on 3 NPCs: one standing, one seated, one walking | head idx may differ per rig, but each passes | |

Also print `[bd+0x10]` raw. `0x10FD8AB` compares it with 1 and its meaning is unknown. Do not use it.

Expected NPC values: no fixed index. A **guess** from the log: NPC 1's rig has `map[7] == 7`, because entries 2..7 form a
chain along local x (0.078, 0.114, 0.127, 0.173, 0.049, 0.049 m). NPC 2's rig does not (its `[7]` is a constant helper
bone at `(-0.021, 0.215, -0.181)`, mirrored by `[5]` at `+0.181`).

Draw a skeleton optionally: lines from each bone to its parent, in world space, for one NPC. A wrong convention shows
up at once as limbs pointing in odd directions.

## 6. Update survival

All patterns are unique in this exe (full-file byte search). RTTI names re-find the vtables (`rtti.py`).

| anchor | RVA | bytes | proves |
|---|---|---|---|
| head/hands/feet index cache | 0x10FD0B0 | `48 83 EC 28 48 89 11 4C 8B CA 83 BA 28 01 00 00 00 4C 8B D1 76 47 33 D2 B8 E2` | map at `bd+0x128` (the `28 01 00 00` in the bytes), FNV hash of 7 (`E2 37 11 5B` follows) |
| animator params: bd from IBoneAnimator | 0xFE52C3 | `4C 8B 4E 50 0F 57 C0 F3` | `+0x50` from the 0x90 subobject = `+0xE0` |
| animator params: parent table | 0xFE52DE | `49 8B 51 78 4D 8B 81 80 00 00 00` | parent begin/end `bd+0x78/+0x80` |
| animator params: map | 0xFE5314 | `49 8D 81 28 01 00 00` | map `bd+0x128` |
| bone world matrix | 0xE6FEA0 | `4C 8B DC 49 89 73 18 4D 89 73 20 41 57 48 81 EC D0 00 00 00 49 8B 40 08` | walk stop `<= 0`, multiplication order |
| quaternion product | 0x7B4A0 | `48 83 EC 18 0F 10 1A 0F 57 C9 0F 28 E3 0F 29 34 24 41 0F 10 30 48 8B C1` | `a ⊗ b` |
| QV → matrix | 0x90E30 | `0F 10 2A 48 8B C1 0F 28 25 ?? ?? ?? ?? 0F 28 CD 0F 28 D5 0F 58 CD 0F C6` | conj convention (rel32 masked) |
| world matrix use | 0x10FDA21 | `41 F7 46 6C 00 00 08 00 74 08 49 8B CE E8 5D A5 E4 FF 0F 28` (unique only with the rel32; masked it has 4 hits, so after an update find it via `0x10FD0B0`'s caller instead) | `m_mTransform` +0x20, dirty bit 0x80000 |
| `ZLinkedEntity` getters | vtable `.?AVZLinkedEntity@@` slot `0x358` / `0x368` | `48 8B 81 38 02 00 00 C3` | `+0x238` bone data, `+0x228` pose |

After an update: re-find `0x10FD0B0` by its pattern and read the map offset out of the bytes. Re-find the animator
pattern for `+0x78`. The FNV constants and the 12-byte node layout are container code and very unlikely to change.

## 7. Not verified, and risks

- **Nothing here has run in game.** Every claim is static. Probe v2 lines 2 to 10 test each one.
- **Root frame:**
  - The verified frame is the `ZLinkedEntity`'s `m_mTransform`. Using the actor's `m_mTransform` is *inferred*: the linked geometry entity is very likely attached to the actor at identity, and the aimbot's foot sits at floor height. Probe line 9 decides it.
  - If it fails, the fix is to reach the `ZLinkedEntity` from the character. Pass 1 lead: `ZHM5BaseCharacter+0xC8 m_pGeomLinkedEntityInterface`, header-only, unverified.
- **`r14` type in `0x10FD3D0`:** `ZLinkedEntity` or `ZLinkedProxyEntity`, from the vtable-shape argument (section 2), not from the typeid. The typeid global `0x4635568` is filled at runtime. All 105 code refs to it are `lea`.
- **Map value range:** the map could in theory contain IDs absent from the rig (miss → -1, handled).
- **`rig2global` length** (`bd+0x100` as end) is *inferred*, so index it only with an index already checked `< n`.
- **Which pose to read:**
  - The network buffer (`X+0x110`) is written by another thread (spin flag `X+0x10C`, pass 1). Pass 1's guard counts torn reads only as a lower bound.
  - The `ZLinkedEntity` pose at `+0x228` is the animator's output copy. It is probably what the game thread itself reads for collision (`0x10FDA7D`). It may be the safer source, but it needs the linked entity pointer (same gap as the root frame).
- **Pass 1 corrections:**
  - Section 5's `rotate(pose[p].rot, …)` must be read as `rotate(conj(q), …)`.
  - Its walk stop `!= 0` should be `<= 0`. `0xE70320` (pass 1) and `0xE6FEA0` differ here, and I did not check whether `0xE70320` uses the same conjugate math. Recipe section 4 follows `0xE6FEA0`, the generic routine.
- **Q5 (dead / ragdoll NPCs):** not reached. The aimbot skips dead NPCs.
- **Second hash map at `bd+0x40`** and `[bd+0x10]`: unknown meaning. Not used.
- **Threading:** all reads stay on the game thread in the SDK frame callback, as now. Nothing is cached across frames: `bd`, the map and the parent table are re-read each frame.
