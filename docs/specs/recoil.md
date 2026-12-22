# Spec: recoil control with head hits

Requested by the user 2026-12-22: a slider from no kick to a Desert Eagle kick. With the aimbot on, shots still hit the
head at any setting. Two modes. The user chose to have everything built in one go.

## What the user sees

In the aimbot part of our window:

- **Recoil** slider, 0 to 100. 0 = no kick. 50 = the game's normal recoil (default, nothing changes). 100 = every gun
  kicks like a Desert Eagle, however small its own recoil is. Saved in `aimassist.ini`.
- **Recoil mode**, saved:
  - **Always hit** (default): the view kicks, and every shot still goes to the locked head, also on fast clicks while
    the view is thrown up.
  - **Wait**: the view kicks, the aimbot drags it back, and a click only fires once the aim is on the head again.

## Rules

- The slider works with the aimbot off too. It then only changes the kick.
- The modes only matter while the aimbot is locked (toggle on, right mouse held, target chosen). Otherwise shooting is
  normal, including spread.
- While locked, random spread is removed in both modes. It comes back the moment the lock ends.
- Only 47's weapon. NPC weapons are never touched.
- A wall or other object in the way still blocks the bullet. No shooting through things.
- Head only, same target the aimbot already has. No new target picking.
- One click is one shot, as the weapon does it. No change to fire rate, ammo or damage.
- Panic key, aimbot off, menu, pause, loading, target dead: normal game behaviour at once, nothing left modified.
- At slider 50 with the aimbot off, the mod changes nothing about shooting.

Agent 0's calls, easy to change: the 50 default, Always hit as default mode, walls still block.

## Done

The user checks in game, offline:

1. Slider 0, 50, 100, aimbot off, pistol: no kick, normal, big kick. Also one automatic weapon.
2. Slider 100, Wait, locked on a head: three fast clicks. Shots come out only when the aim is back, each at the head.
3. Slider 100, Always hit: three fast clicks. View jumps, all three hit the head.
4. Let go of right mouse, shoot a wall: normal spread and the slider's kick.
5. Lock on an NPC behind cover: the bullet hits the cover.
6. NPCs shoot at 47 as normal.
