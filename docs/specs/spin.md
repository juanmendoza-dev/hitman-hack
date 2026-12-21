# Spin (spinbot): 47's body turns in place

Status: approved by the user and built 2026-12-21 (`../reviews/spin-impl.md`), not run in the game, Agent 2 review open. Offline / single-player only. Cosmetic.

## What the user gets

- A **Spin** checkbox and a **speed** slider on the Misc tab.
- Ticked: 47's body spins in place. Camera, aiming, walking and the aimbot behave as before.
- Unticked: 47 is normal on the next frame.

Defaults (change any of them):

- Off at every game launch. The speed is remembered.
- Speed 720 deg/s, slider 90 to 1800. One direction. No hotkey.
- Keeps spinning while the aimbot is locked. `PROJECT.md` item 13 said it should pause, but that assumed the spin
  would turn the real character. This method only changes what is drawn.

Not in scope: arm poses ("helicopter"), spinning NPCs, spinning held items, turning the camera.

Known limits:

- Held and holstered items are attached separately and will probably stay still.
- Anything bound only to bone 0 will not spin: the game gives bone 0 an identity skinning matrix (`0xe729ff`).
- There is no known "in a cutscene" flag, so 47 will probably spin in cutscenes too.

## Approaches

1. **Change the pose copy that gets drawn (chosen).** Nothing in the game is written. Items don't spin.
2. Turn the real character transform each frame and turn it back. Items spin, but camera offset, throw and weapon
   origins, hitboxes and saves can see it.

## Method

Read `spin-part-c.md` and `../reviews/spin-probe-impl.md` first. Where they differ from this file, this file wins.

Reuse the two probe hooks (`0x11cf7d0`, `0xe72ee0`, **seven** arguments). Don't create a second pair. The probe's
logging and checkbox go away. In the inner hook, for 47's job only: copy the pose into our buffer, turn it, and pass
the copy to the original.

### Correction to spin part C: rotating bone 0 does nothing to the body

Read by Agent 0 in `re-work\text.asm`, `0xe71fd0` (called from `0xe725b0`), 2026-12-21, static only:

- The output matrix of bone 0 is set to **identity** before the loop. The loop starts at bone 1 and composes each
  bone with its parent's matrix (`max(parent, 0)`).
- Bone 0's own transform is written into output slot 0 **after** the loop. Children never see it.

So rotating bone 0 would only move vertices bound to bone 0 itself. Instead, change **bone 0 and every bone whose
parent is <= 0**. Everything below them follows.

**Goal, whatever the convention:** each changed bone's final matrix equals its original matrix followed by one shared
yaw about model Z.

**Quaternion order.** The game rotates by the **conjugate** (`bone-head-index-research.md` section 4;
`BoneRead.cpp` `RotConj`, seen lining up in game). With `y = (0, 0, sin(a/2), cos(a/2))` and Hamilton products:

- `rot' = rot * conj(y)` (not `y * rot`)
- `pos' = rotate(y, pos)`, keeping `pos.w`
- Scale (tail) is copied unchanged.

That convention was read from other game routines, not from `0xe71fd0`. So Agent 1 must test off-game before wiring
the hook: random non-identity quaternions, positions and scales through a copy of the `0xe71fd0` math (check the sign
constant at `0x141d50e30`), and the new matrix must equal original times yaw.

### Pose layout

- Header `pPose`: `+0x08` transforms, `+0x10` count, `+0x18` has-tail byte.
- Data: `count + 1` entries of 32 bytes (quaternion xyzw, then position), then, if has-tail, `count * 12` bytes at
  offset `(count + 1) * 32`. Confirmed at `0xe72f7d..0xe72fc7`: the game hands that tail to `0xe71fd0` as one
  3-float per bone (used like a scale). 47's pose has a tail on every frame (probe log).
- Parent table: `pBoneRig + 0x78` / `+0x80`, int32 per bone.

Agent 1 re-checks both reads in the disassembly before writing the copy.

### Safety rules for the hook

- Buffer: fixed size, 16-byte aligned, `thread_local`, for up to 512 bones. No allocation, lock or log call.
- Header: copy as raw bytes and repoint the data. Never construct or destroy an SDK pose object.
- Every call, before changing anything: pose and data non-null, count 1 to 512, count equals `nBoneCount`, parent
  table at least count long, bone 0's parent is -1, no other parent below 0. Reads are inside `__try`. Any failure:
  call the original with the original arguments.
- This per-call check replaces the probe's one-off rig check. That one never re-ran after the rig pointer changed.
- Never write `[entity+0x228]`, `[entity+0x230]` or the entity transform.

### Angle and gating

- The game thread advances the angle once per frame from game delta time, and publishes current and previous
  together in one 64-bit atomic. First frame: previous = current.
- Call 0 uses current, call 1 (previous pose, for motion blur) uses previous. Call 1 never ran in the probe log, so
  it is untested.
- Pass through when: box off, wrong game build, pattern not unique, loading stage not playing, no player, or the job
  is not for `[player+0xC0]`. Re-read the player every frame.
- Paused needs nothing: no jobs run while paused.
- Yaw is about Z. Z-up is inferred. In game, a tumbling or twisted body means a wrong axis or a wrong quaternion
  order.

## Gain fixes, same branch, first

Separate commits before any spin code, from `../reviews/combined-review.md`:

- **C1** (Medium): a wrong saved aim gain is dropped when the target is lost before the gain is confirmed.
- **C2**: a pending gain save or delete is written on the frame the press ends. (Not on unload as first planned: the SDK
  holds the mod loader's mutex there, so writing a setting would hang.)
- **C3**: a stored `u_ref` that is too large gets dropped.

## Branch and build

Branch `spin` off `spinprobe`, worktree `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone`. Only
`Mods/AimAssist`. No SDK change. Nothing is installed without the user's say-so.

## Review

Agent 2 is needed: it runs on render worker threads and feeds modified data to the game.

## In-game test (offline)

1. Tick Spin on the Misc tab. 47 spins upright, head, hands and clothes together. Note anything that stays still.
2. Look at the shadow and any reflection, and for smearing with motion blur on.
3. Walk, run, crouch, aim and shoot. The camera and reticle behave as normal.
4. Move the slider. The speed follows.
5. Right-mouse aimbot while spinning. It locks as before.
6. Pause and resume. Go to the main menu and load the mission again.
7. **Change disguise**, then **save and load**. 47 still spins afterwards.
8. Untick. 47 faces the normal way at once.

Gain fixes: aim normally on a few targets. It should lock as before, with no twitch on the second launch.

## Done means

- Builds clean, with an Agent 1 self-check report and a list of what is untested.
- Agent 2 has no open Critical or High finding.
- The user sees steps 1 to 8 pass.
