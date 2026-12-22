# Recoil control: implementation notes

Branch `recoil` off `perf` (`fe64d6ff..ff79c34d`, 5 commits, on `mine`). Spec: `docs/specs/recoil.md`. Not installed, never run in the game.

## Status

- `BUILD OK`, no new compiler warnings.
- New off-game test passes (`tools/recoil`). It runs the game's own recoil, recoil update and bullet direction functions from a copy of the exe. Old tests pass too: spin, head bone, tracers.
- Unproven until the in-game test: that the offsets hold on live objects, the feel of the kick, and Wait's timing with a real gun.

## What each hook does

Addresses are RVAs in HITMAN3.exe 3.300.1.0.

| Hook | Function | What it does |
|---|---|---|
| SDK detour | `RecoilWeapon` 0x6ecb90 | After the original, applies the slider to this shot's kick. |
| MinHook | bullet direction 0x7077E0 | While locked, returns the direction from the bullet's start to the head. The game's random cone is skipped, so there is no spread. |
| MinHook | trigger 0x6EB710 | Wait mode, aim off the head: skipped this frame, so the click stays in the game's own "pending" bit. |
| MinHook | burst 0x708440 | Wait mode, aim off the head: the next bullet of an automatic is held. |

- With no lock, the three MinHook hooks go straight to the original. At slider 50 the kick hook only reads. So 50 with the aimbot off changes nothing.
- The hooks are created at mod load and disabled, as in Spin, and enabled at engine start. They need the exact build and the expected bytes at all three addresses. All three or none.
- The bullet still flies as a normal projectile, so cover blocks it. It leaves from the same point the direction is worked out from (spawn position at 0x7090ff and 0x709633).
- The lock (head, its speed, on the head or not, 47's entity) is published once per frame and ignored after 100 ms.

## Slider

- 0 to 49: the kick times slider / 50.
- 51 to 100: blends each gun toward the Desert Eagle: kick up, kick right, kick time, recovery time and recovery share. The last three matter because many pistols never recover, so a 5 degree kick would stay up.
- The Desert Eagle numbers are the game's own for its .50 AE magnums (Pistol Striker, El Matador), read from the repository in `chunk0patch4.rpkg`: 5.0 deg up, 1.0 right, limit 40, kick 0.03 s, recovery 0.7 s, share 0.6. They are at the top of `RecoilMath.h`.
- Guns that already kick harder keep their own kick (Shotgun Standard: 8 deg), so raising the slider never weakens one.

## Aim

- World space, metres, Z up. Direction = normalize(head + velocity x flight time - start), w = 0, as the original returns.
- Flight time = distance / bullet speed, at most 0.5 s. Most pistols are 10000 m/s, so it is 0. Shotguns, magnums and most snipers are 500 m/s: a runner at 50 m needs 0.4 m of lead.
- Shotguns: the pellet pattern is centred on the head. Pellets still spread around it by the gun's pattern.

## Wait

- Fires when the crosshair is within 10 cm of the head and the last kick has reached the view.
- A held click is forgotten, never fired later, when the lock ends, the gun changes, updates stop for 0.1 s, or a second passes. With the button still down when the lock ends, the gun shoots as normal.
- Letting the button go ends an automatic's burst even while a bullet is held: 0x6eb385 goes to 0x705890, which sets to-fire = fired by itself.
- **Fast clicks merge.** The game keeps one pending click, so three clicks during one hold give one shot. I did not add a queue: that would fire shots after the user stopped clicking.

## Writes to game memory

| Where | What | When |
|---|---|---|
| Recoil controller +0x48, +0x4C | kick, degrees | per shot, slider not 50 |
| Recoil controller +0x28, +0x24, +0x2C | kick time, recovery time, recovery share | same |
| Weapon control +0x18 + 4 x hand | clears bit 8 | a held click is forgotten |
| Weapon control +0x6E, 2 bytes | 0: the gun is no longer raised to fire | same, only if neither button is down and 47 isn't aiming |

- The game sets all five controller fields again on every shot. The kick writes are skipped if a value isn't finite, and the total is limited (40 deg at 100).
- The two weapon control writes are what the game does itself at 0x6ea950, for one hand and with the aiming check added. Without the second, the gun could stay raised: the game's button-up code skips its lowering timer while a click is pending. While aiming it is left alone, because the game would raise the gun again.
- Below 50 the three timing fields get their own value back.

## Offsets and how they were checked

All from the disassembly.

| Offset | Meaning | Check |
|---|---|---|
| weapon +0x358 | owner | SDK header; read in 0x70a390 |
| weapon +0x780 | bullet speed | 0x7093ab copies it to the projectile's speed; repository `MuzzleVelocity` |
| weapon +0x808 | 9 recoil floats | getter used at 0x6ecbbd; same order as the repository values |
| weapon +0x938, +0x940 | to fire, fired | 0x70850e |
| controller +0x18 to +0x54 | delay, times, max, kick, accumulated | 0x6ecb90 and 0x6ec9b0, both run in the test |
| control +0x18 | trigger flags | 0x6eba30 writes them, 0x6eb710 reads them |
| control +0x60 | aiming | 0x6ea731, 0x6eb3b8 |
| control +0x6E, +0x6F | gun being raised, gun up | 0x6eb480 sets them on a press, 0x6eb46b and 0x6ea967 clear them, 0x6eb850 reads +0x6F |

If a recoil offset is wrong, it shows: the controller must hold the gun's own numbers after the original ran. If not, nothing is written, the menu says so and the log has `OFFSETS DON'T FIT`.

## Aimbot safety stops

- A shot now counts from when it is fired, not only from the click. The grace lasts until the kick and its recovery are over.
- During it, the lost-target cone and the turn cap are wider (4 kicks, at most 40 deg), and the soft start may turn half a kick more per frame.
- A target lost during it no longer deletes the stored gain.
- In a model of the lock, an automatic at 100 and 60 fps ran 97 deg off target without the soft start change, 5.4 deg with it. It is a model of our loop, not the real code.
- This also applies at slider 50 while the aimbot is locked.

## Self-check

- Null checks: controller, weapon and player. The bullet, trigger and burst hooks use the pointers the game's function is about to use itself.
- Loops: fixed counts only.
- No game pointer is kept across frames. The weapon and 47 are kept as numbers and only compared.
- No allocation, lock or log call in a hook. The frame update writes the log.
- Files: `Mods/AimAssist` and `tools/recoil`. No SDK change.
- No new dependency, no network. The game's files were only read.

## Not covered

- Wait with Lead turned down: earlier notes give an 11.8 cm miss on a walking target at 60 fps, outside the 10 cm limit. Those clicks would be forgotten after a second. The default Lead of 1 is fine. The Wait model only used a target standing still.
- Dart guns (50 m/s): lead is limited to 0.5 s, and drop is ignored.
- The gun and arm animation is not changed, only the view.
- Head bone on but unreadable: shooting is normal until it reads again.
- The panic key ends the lock and both modes. The slider stays, because it works with the aimbot off.
- Dual pistols: the hooks handle each hand, but the camera only reads the right hand's kick.

## In-game test

Installing needs both DLLs from this build, because `perf` changed `ZHMModSDK.dll` and isn't installed yet.

1. Log after start: `[Recoil] hooks on: bullet direction, trigger, burst`.
2. Aimbot off, pistol at a wall: slider 0 no kick, 50 normal, 100 big kick. Repeat with an automatic. The log prints one `[Recoil] gun:` line per gun and slider value. For an ICA 19 it should start `right 0.050 up 0.750` and say 10000 m/s.
3. Slider 100, Always hit, locked: three fast clicks. The view jumps, all three hit the head.
4. Slider 100, Wait, locked: three fast clicks. Shots only come with the aim back, each at the head. Fewer than three shots is expected if the clicks came during one hold.
5. Same with an automatic, button held: it fires in steps, and stops when you let go.
6. In Wait, click while the view is up and let go of right mouse at once: no shot comes later, and 47 lowers the gun as normal.
7. Let go of right mouse and shoot a wall: normal spread.
8. Lock on an NPC behind cover: the bullet hits the cover.
9. NPCs shoot at 47 as normal.
10. A second after shooting stops, the log has `[Recoil] so far:`. "Sent to a head" should match the shots fired while locked.
