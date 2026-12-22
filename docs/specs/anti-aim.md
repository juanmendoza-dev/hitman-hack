# Anti-aim: 47 looks down (and spins)

Status: written 2026-12-21 at the user's request, not built. Offline / single-player only. Cosmetic.

## What the user gets

On the Misc tab, the "Spin" group becomes **Anti-aim**:

- **Spin** and **Spin speed**, as today.
- **Look down**: 47's head bends to the floor.
- **Look-down angle**: 0 to 80 deg, default 60.

Either box works alone or with the other. Both are off at every launch. The angle is saved.

Drawn only: hitboxes, camera, aiming and walking don't change, and it isn't expected to make NPCs miss.

Not in scope: jitter or backwards yaw, fake angles, bending the spine, NPCs, hotkeys.

## Base

Branch `anti-aim` off `ui-cleanup` (`70194e65`), which is installed. Read `spin.md`, `../reviews/spin-impl.md` and
`bone-head-index-research.md` sections 2 to 4 first. Same two hooks, same copy of the pose. Nothing in the game is
written.

## Which bones

Neck (global ID 5, else 6) and head (ID 7), half the angle each. Leave the spine alone: the arms hang off it and held
items are attached separately, so bending it would pull the hands off the gun.

The inner hook's `pBoneRig` is the bone data object (seen in game for 47: `render rig == checked bone data` in
`../logs/2026-12-21-spinprobe-ZHMModLoader.log`). So the ID map is at `pBoneRig + 0x128`, laid out as `BoneRead.cpp`
reads it.

47's own map has not been read in game. Check at run time: both lookups succeed, indices are in `1..count-1` and
distinct, and the head's parent chain passes through the neck.

## Method

The spin's shortcut only works for root children. For a deeper bone `b`, keep its position and set:

```
rot'[b] = rot[b] * Qp * conj(p) * conj(Qp)
```

- `Qp`: the parent's normalised model rotation from the **original** pose, composed as `cur * parent`, stopping at
  parent <= 0.
- `p`: this bone's share of the pitch, about 47's left-right axis. Neck and head use one shared axis, so they add up.
- The game rotates by the conjugate quaternion (`spin.md`). Prove the formula off-game before wiring it.

**Order: pitch first, then the existing yaw.** The other way round, the head tilts sideways as he spins.

**Which way is down:** don't guess forward. Derive the left-right axis from the thigh positions (IDs 8 and 16) or from
existing evidence, and keep the sign in one place. Looking up instead of down is a test failure.

## Hook changes

- `g_Enabled` means both "Spin is ticked" and "hooks are on" today. Split it. Hooks are on while either box is ticked;
  yaw is 0 when only Look down is on. Unticking one must not stop the other.
- Look up neck and head on every call, inside the existing `__try`, with bounded map and parent walks. The rig can
  change with a disguise: cache no pointers, and don't call `BoneReader` from the worker thread.
- If a lookup fails, skip only the pitch. Spin keeps working, and Look down shows its reason beside the box.
- The safety rules in `spin.md` still apply: no allocation, lock or log call in a detour, no writes to game memory.

## Settings

Keep `spin/speed`. Add `spin/look_down_angle` (60, clamped 0 to 80). "Reset UI settings" behaves toward it as it does
toward the spin speed. Update `Spin.h`'s draw function or add a second one; the angle slider is greyed out while Look
down is off.

## Off-game tests (`tools/spin` in the notes repo)

- Neck, head and their descendants equal the original turned about the right joints.
- Every other bone matches the spin-only result.
- Angle 0 gives today's spin, bit for bit.
- Missing ID and corrupt map fall back to spin only.

## In-game test (offline)

1. Look down alone: 47's head bends to the floor, not up, not sideways.
2. Spin alone, as before.
3. Both, then untick each in either order. The other keeps going.
4. Walk, run, crouch, aim, shoot. Note clipping in odd poses.
5. Aimbot with both on. It locks as before.
6. Change disguise, then save and load.
7. Restart the game: both off, angle remembered.

## Known limits

- The angle is added to the current animation, so some poses may clip or look past 80.
- Hats or glasses attached as separate items may not follow the head.

## Review

Agent 2 recommended: the hooks' on/off handling changes and there are new map reads on render worker threads.
