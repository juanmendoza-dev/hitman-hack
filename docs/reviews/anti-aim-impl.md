# Anti-aim (look down): implementation notes

Branch `anti-aim` off `ui-cleanup` (`70194e65`), worktree `ZHMModSDK-headbone`, pushed to `mine`. Only
`Mods/AimAssist/Src/Spin.cpp`, `Spin.h`, `SpinPose.h`, `Ui.cpp` and `Ui.h` changed. **Built and tested off-game. Never
run in the game, not installed, not reviewed by Agent 2.**

`BUILD OK`, no compiler warnings (the `binrw` notice comes from a Rust dependency, as before). `AimAssist.dll`: 2287104
bytes, SHA-256 `d8907d25...80d881`.

## What was built

- Misc tab, group **Anti-aim**: Spin and Spin speed as before, plus **Look down** and **Look-down angle** (0 to 80,
  default 60, saved as `spin/look_down_angle`). Both boxes are off at launch. "Reset UI settings" leaves the angle alone,
  as it does the spin speed.
- Same two hooks. They are on while either box is ticked. Look down alone means no yaw.
- Neck and head each take half the angle about one shared axis. This happens in our copy of the pose, before the yaw.
- The bones are looked up on every call. If that fails, only the look-down is skipped and the reason shows beside its box.

## Which way is down

The axis is the level line from 47's right hip (ID 16) to his left hip (ID 8), taken from each pose. A positive turn about
it is down. `LeftAxis` in `SpinPose.h` is the only place that decides this. Three things agree on the sign:

1. **Handedness.** The camera basis was seen in game with det +1, so the world is right-handed, and Z is up. In such a
   space, turning about "left" takes "up" towards the front.
2. **Pose data.** In the 2026-12-17 bone log, both NPCs' pelvis rotations put the first-listed hip at model +X and turn
   local +y to about model -Y. The toe and face-like bones have local offsets along +y, so they point to -Y if the bones
   in between are roughly unrotated (not in the log). Left cross up is -Y too.
3. **Game code.** `spin-part-b.md` has the game using the negated Y row as 47's forward.

Taking the first-listed hip as the left one is inferred, because that log has no bone IDs. 47's own pose was not looked at.

## Differences from the spec

- **Arms on the neck.** The spec says the arms hang off the spine, but nothing on file shows 47's bone tree. If an upper
  arm turns out to hang off the neck, the neck stays still and the head takes the whole angle, so the hands stay on the gun.
  Nothing on screen says when this happens.
- **Object check.** The bone map is read only if the rig object has the bone data vtable (`0x1F12268`, as in
  `BoneRead.cpp`). The spin probe log shows 47's rig pointer changing during a session.
- **Level axis.** If the hips are less than 2 cm apart seen from above (lying on his side), the look-down is skipped.

## Off-game tests (`tools/spin`, output in `spin_test_output.txt`)

They run against the game's own skinning code. All pass, the old spin tests included.

- **Bend:** 200 random rigs per case, compared with a textbook rotation about the neck and head joints. Largest error 7e-6.
  Controls (no bend, opposite angle) fail the same comparison.
- **Every other bone:** bit-identical to spin only.
- **Angle 0:** today's spin, bit for bit.
- **Direction:** a figure built from the log's NPC 2 pelvis and hips goes from 11 deg down to 71 deg down at 60. The spine, neck
  and head offsets in it are made up.
- **Fallbacks:** missing head ID, wild map pointer and wrong object type each give spin only, bit for bit, plus the right
  reason. No ID 5 falls back to 6.
- **Boxes:** each alone, both, unticked in either order, Stop.

The hook test did not compile at first: the menu cleanup had added a tooltip call its stand-in lacked. Fixed there.

**Limit found: uneven bone scales.** The bend is exact unless the head, or a bone above it, is scaled differently along x, y
and z. Then the head also skews a little, and no rotation can avoid that. With every scale up to 10% off at random, the test
figure still looked down by at least 47 of the 60 deg. 47's real scales have not been read.

## Self-check

| Check | Answer |
|---|---|
| Allocation, lock or log call in a detour | None |
| Writes to game memory | None, except MinHook's two prologue patches while a box is ticked |
| Map and parent reads | Inside their own `__try`, so a fault there doesn't stop the spin |
| Loops bounded | Map chain 64 steps, parent walk the bone count |
| Half-done bend | Not possible: both rotations are worked out before either is written |
| Game pointers kept | Still one, 47's entity, compared and never followed |
| MinHook calls | Only when the first box goes on or the last goes off |
| Spin, aimbot, ESP | Spin output unchanged in the tests. Aimbot and ESP files not touched |

## Untested

- Everything in the game, including 47's bone ID map, his real scales and how the bend looks.
- The base: the tracers and menu cleanup builds under this one have no recorded in-game result. A menu or ESP problem may
  come from those.
- The menu: layout, the reason texts, saving the angle. Only compiled.
- Twisted poses: the axis follows the hips, so the head may tip a bit sideways when his chest is turned, for example while
  aiming.
- Hats and glasses, disguise change, save and load, cutscenes, motion blur.
- A failing MinHook call. It should untick both boxes.

## Test steps (offline)

Ask Agent 0 to install it first. The boxes are on the Misc tab under **Anti-aim**.

1. Tick **Look down**. 47's head bends to the floor. Up or sideways is a fail. If nothing happens, note the grey text
   beside the box. If only the head tips while the neck stays straight, write that down: his arms hang off the neck.
2. Drag **Look-down angle** from 0 to 80. The head follows.
3. Untick it and tick **Spin**. It spins as before.
4. Tick both. Untick Spin: the head stays down and he faces the normal way. Tick Spin again and untick Look down: he keeps
   spinning with a normal head.
5. With Look down on, walk, run, crouch, aim and shoot. The hands stay on the gun. Note clipping or a tilted head.
6. Use the aimbot with both on. It locks as before.
7. Change disguise, then save and load. Both still work.
8. Restart the game. Both boxes are off and the angle is remembered.

## For Agent 2

Start with `BendCopiedPose`, `SetTicked` and `OnFrameUpdate` in `Spin.cpp`, then `FindPitchBones` and `BendHead` in
`SpinPose.h`.
