# Bone probe (read-only in-game check of the bone chain)

Status: **built, not run in-game, not reviewed yet.**

- Mod: `Mods/BoneProbe/` in the SDK clone, branch `bonememprobe` (local only, off `aimbot` `4827dc27`, head
  `292cfced`). The clone is left checked out on `bonememprobe`, so the next `build-aim.bat` builds this branch.
- DLL: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\_build\x64-Release\Mods\BoneProbe\BoneProbe.dll` (not installed).
- Build: `PATH="$HOME/.cargo/bin:$PATH" RUSTUP_TOOLCHAIN=nightly cmd //c "C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\build-aim.bat"`
  (Git Bash). Without `RUSTUP_TOOLCHAIN=nightly` the SDK's Rust header step fails, and that has nothing to do with this mod.
- Game: HITMAN3.exe **3.300.1.0** only. The exe's PE timestamp is `0x6B128685`, and the dump prints it, so a log from another build is
  obvious.

The probe tests the static findings in `bone-data-research.md`. It does **not** read a head position.

## What it checks

Each frame, for the selected NPC, the probe runs these steps in order. It stops at the first FAIL.

| # | check | pass condition |
|---|---|---|
| 1 | `iface = *(actor + 0x90)` | vtable `== base + 0x1F3EBB8` (IMorphemeEntity subobject) |
| 2 | `ent = iface - 0x88` | vtable `== base + 0x1F3EC80` (ZMorphemeEntity) |
| 3 | `*(actor + 0x88) - 8 == ent` | equal. A mismatch is **WARN**, the run continues |
| 4 | `net = *(ent + 0x150)` | vtable `== base + 0x1F37370` (ZMorphemeNetworkInstance) |
| 5 | `bd = *(ent + 0xE0)` | vtable `== base + 0x1F12268` (ZAnimationBoneData) |
| 6 | `X = *(net + 0x18)` | non-null and readable. Prints busy `*(int*)(X + 0x10C)` |
| 7 | `begin = *(X + 0x110)`, `end = *(X + 0x118)`, `n = (end - begin) / 32` | `end > begin`, `(end - begin) % 32 == 0`, `20 <= n <= 400`. Prints `n` and `*(uint32*)(bd + 0xB0)` |
| 8 | entries `[0]`, `[1]`, `[7]`, `[n-1]` | all 8 floats finite, quaternion length 1.0 +- 0.05. Prints the raw rot and pos |

States: PASS (green), WARN (yellow, step 3 only), FAIL (red), FAULT (magenta: a read faulted inside the `__try`
and was caught), "not run" (grey).

**Busy and torn frames.** If the busy flag is 1, the probe skips the array read that frame and counts the frame as busy.
After the copy it re-reads `X`, the busy flag, `begin` and `end`. If any of them changed, or the flag became 1, it drops
the copy and counts the frame as torn. This guard is inferred from the spin-wait the game does. The research did not
prove it. The window keeps the last good result and shows its age.

**Buttons**

- **Next actor** steps through every actor, dead ones included, nearest first. **Nearest alive** goes back to
  automatic selection, which is the default.
- **Record 3 s** records entries `[1]`, `[7]` and `[n/2]` every frame for 3 s (400 frames at most), then prints the
  min and max of every **rot and pos** component. For each one it says "constant" or "changed by up to X". It also
  counts busy, torn and failed frames. The selected NPC stays locked while recording. If the NPC disappears, the
  recording stops with the reason "actor gone".
- **Resolve head ID** calls `GetBoneID` once with `"head"` and once with `"zzz_not_a_bone"`. Expect `7` and `-1`.
  Before the call it checks that the 24 bytes at the function match the spec's anchor (section 6). If they don't, it
  refuses to call.
- **Dump to log** writes everything as `[BoneProbe] ...` lines: SDK version, PE timestamp, base, every offset
  constant, the selected actor, the step results, the sampled entries, the head-ID result, the recording result and the
  full per-entry table.
- **Every entry (diagnostic, not the head)** is a collapsible list of the local pos and |q| for every index
  `[0, n)`. The parent table has not been located, so these positions are parent-relative. The highest z here
  does **not** mean "head". The probe never picks an index.

## In-game test script

1. Installing is the call of Agent 0 or the user. Copy `BoneProbe.dll` to the game's mods folder only when they say
   so, then enable it in the SDK mod menu.
2. Start a **single-player, offline** mission. Stand within a few metres of one idle NPC. Open the SDK menu and
   click **BONE PROBE**.
3. Press **Dump to log** and paste the `[BoneProbe]` lines back.
4. Press **Resolve head ID** and paste the line that starts with `head ID:`.
5. Press **Record 3 s** while the NPC idles or walks. Wait for "ended" and paste the `record` lines (or press Dump
   to log again).
6. Repeat steps 2 to 3 for a **seated** NPC, then for a **dead or ragdolled** one. Use **Next actor** to reach a
   dead one. Nothing here should crash.
7. If the game crashes, say what you pressed last and send the newest `ZHMModLoader.log`.

## How to read the results

- **Steps 1 to 8 all PASS (step 3 may WARN), and "changed" in the recording:** the chain is real and the array
  updates. The next research pass then looks for the head index.
- **FAIL at step N:** the chain breaks at link N. The dump shows what was there instead, for example the actual
  vtable RVA.
- **FAULT at step N:** a read faulted even though the memory looked readable. Treat it like FAIL at N.
- **"constant" for rot and pos of every recorded entry on a moving NPC:** that array is a bind pose, not the live
  pose. If **pos is constant but rot changed**, that is expected for a live skeleton: local bone translations are
  bone lengths and mostly stay fixed, while rotations animate. For this reason the probe records rot as well as pos,
  which differs from the prompt (see below).
- **Busy or torn close to the frame total** (the `this actor: busy X / torn Y of Z frames` line, reset on every actor
  change): the game thread almost always sees the buffer mid-write. The busy-flag
  model is then wrong, or the read needs a different time in the frame.
- **Step 7 bone count different from `bd + 0xB0`:** the network array and the rig disagree. Note both numbers.
- **Head ID 7 / -1:** the registry address and name-to-ID mapping are confirmed. Anything else: report it, nothing
  uses it.

## Offsets used (all in one block at the top of `BoneProbe.cpp`)

| constant | value | spec row (`bone-data-research.md`) |
|---|---|---|
| actor morpheme ref / iface | `+0x88` / `+0x90` | sec. 2 "ZHM5BaseCharacter -> morpheme entity" (header only, unverified) |
| ZMorphemeEntity primary vtable | RVA `0x1F3EC80` | sec. 2 "ZMorphemeEntity subobjects" |
| IMorphemeEntity vtable, offset | RVA `0x1F3EBB8`, `+0x88` | sec. 2 "ZMorphemeEntity subobjects" |
| bone data ptr / vtable | `+0xE0` / RVA `0x1F12268` | sec. 2 "ZMorphemeEntity -> bone data" |
| bone data count | `+0xB0` | sec. 2 "pose -> transforms" (`0xFE5020`) |
| network ptr / vtable | `+0x150` / RVA `0x1F37370` | sec. 2 "ZMorphemeEntity -> network instance" |
| X, busy, begin, end | `net+0x18`, `X+0x10C`, `X+0x110`, `X+0x118` | sec. 2 "network instance -> live pose (lead)" |
| GetBoneID / registry | RVA `0xE71000` / RVA `0x316C5E0` (passed as an address) | sec. 4 "Runtime name -> ID" |
| GetBoneID anchor bytes | `48 89 5C 24 08 ... 48 8B` (24 bytes) | sec. 6 "GetBoneID" |

Every number in the prompt matches the spec. They were also checked against the exe copy in `re-work`. The five vtable
RVAs resolve through RTTI to `ZMorphemeEntity` (offsets 0, 0x88, 0x90), `ZMorphemeNetworkInstance` and
`ZAnimationBoneData`. The GetBoneID bytes match.

## Safety

- The chain makes no direct dereferences. Every read goes through `ReadValue` / `CopyBytes`, which check for
  null, alignment (8 for pointers) and a size of 64 KB at most. `VirtualQuery` must report every region in the range
  as `MEM_COMMIT` and readable, and not `PAGE_GUARD` or `PAGE_NOCACHE`. The whole chain also runs inside
  `__try/__except`.
- The probe never reads the array when step 7 fails. It copies exactly `n` entries, so index `n` is never read.
- The probe never writes game memory and installs no hooks or detours.
- Game calls:
  - `GetBoneID`: on a button press only, on the game thread, guarded by the byte check and `__try`.
  - SDK calls for picking the actor, the same ones AimAssist makes: `GetCurrentCamera`, `IsAlive` (a virtual call),
    and `QueryInterface<ZSpatialEntity>`.
- The probe does nothing while its window is closed, unless a recording is running.

## Changes from the prompt

1. **Record 3 s records rotation as well as position.** A live skeleton's local translations are mostly fixed bone
   lengths, so a position-only test could report "constant" for a live pose. The pos lines are still printed
   separately.
2. **A "Nearest alive" button** to leave manual selection.
3. **The GetBoneID byte check** before the call.
4. **The game build string is not available** from the SDK. The dump prints the SDK version and the exe's PE timestamp
   instead.
5. **Actor selection is not behind the safe helper.** Picking the nearest alive NPC needs `IsAlive`, a virtual call
   into game code, so section 7's "no game calls beyond GetBoneID" is not strictly met. Selection reads
   `m_activatedActors`, `QueryInterface<ZSpatialEntity>`, `m_mTransform` and `GetCurrentCamera()` through plain SDK
   accessors, the same way AimAssist does. Only the bone chain goes through `ReadValue` / `CopyBytes`. The reviewer
   should decide whether that is acceptable.
6. **All `n` entries are copied every frame**, not only the 4 that 5.4 names, because the every-entry table needs
   them. That is at most 12.8 KB and makes the window for a torn read slightly larger.

## What this does not prove

- That the array is **per NPC**. Compare `X`/`begin` across two NPCs in two dumps. Different addresses with "changed"
  values support it, but do not prove it.
- **Which index is the head.** 7 is a global ID, not an array index. The global-to-rig remap is still not found.
- **Model or world positions.** The parent table is not located and no composition is done. The every-entry table
  is local values only.
- That "busy == 0 and unchanged after the copy" really means a consistent snapshot. This is inferred, not proven.
- That `ZAnimationBoneData` is the rig resource. Its count is only printed next to `n`.
- Anything about NPCs that are not in `m_activatedActors`, such as culled or far-away NPCs.

## Biggest risks

- If `GetBoneID` faults inside its lock, `__try` catches the fault, but the registry lock may stay held. That could
  freeze the game later. The byte check makes a wrong-build call unlikely, but it cannot rule this out.
- Reading memory another thread is writing can give mixed values. The torn guard narrows this window but does not
  close it. Values are only displayed, never acted on.
