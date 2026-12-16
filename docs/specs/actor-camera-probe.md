# Spec: actor and camera probe

Status: draft for Agent 1. Written 2026-12-15 by Agent 0.

## Why this exists

Aim assist needs two things to be right: where actors are, and where the camera is looking. Both come from SDK
struct layouts that nobody has checked against game 3.300.0.0 (the pattern scan only proves function starts match).
This feature is read-only. It reads those values, shows them, and lets the user confirm in-game that they are real.
No aiming, no writes to game memory.

## Behavior

A mod named `AimAssist` (the existing stub in `Mods/AimAssist`, to be registered in the root `CMakeLists.txt`
`MODS` list) adds an ImGui window, toggled from the mod's `OnDrawMenu` entry. While open, each frame it shows:

1. **Player:** world position (x, y, z) of the local player (`SDK()->GetLocalPlayer()`).
2. **Camera:** world position, forward vector (unit length), and vertical FOV in degrees of the current camera
   (`Functions::GetCurrentCamera`, as `DebugMod` does).
3. **Actor table:** every valid entry in `Globals::ActorManager->m_activatedActors`, sorted by distance to the
   camera, capped at the nearest 15. Per row: actor name (`m_sActorName`), alive/dead (`IsAlive()`), world position
   of the actor's spatial entity, distance to camera in metres, and the `SDK()->WorldToScreen` result (x, y, or
   "off-screen").
4. **Markers:** a small cross on the screen at each nearest actor's projected position, plus the name. This is the
   key visual check: if markers sit on the NPCs, transform, camera and projection are all correct.
5. A **"Dump snapshot to log"** button that writes the same data once via the SDK `Logger`, so the user can paste it
   back to Agent 0.

## Coordinate conventions (Agent 1 must confirm and state these in the code and report)

- Units: Glacier world units are metres.
- Handedness and axes: do not assume. Determine from the SDK (`SMatrix`, `ZSpatialEntity::GetObjectToWorldMatrix`,
  `WorldToScreen`) which local axis is "forward" for a camera and which is "up", and write down how you decided.
  The probe's forward vector must point where the camera visibly looks. If it doesn't, the convention is wrong.

## Edge cases (all must be safe, none may crash)

| Situation | Required behavior |
|---|---|
| Not in a mission (main menu, loading) | Window shows "no player" / "no camera". No dereference of null. |
| Local player ref null or its interface pointer null | Same as above. |
| Current camera null | Skip camera and actor-screen data, still show player. |
| Actor entry null, or its spatial entity null | Skip that entry. |
| Scene unload during frame | Don't cache raw actor pointers across frames. Re-read every frame. |
| Actor dead | Show it, flagged dead. |
| Zero actors | Table shows "none". |
| Off-screen / behind camera | `WorldToScreen` false: show "off-screen", draw no marker. |

Reason this matters: this is an injected DLL. One null or stale pointer crashes the whole game, with no error
dialog. Bound all loops by the array's real size (`TMaxArray` holds 500; do not trust `NextActorId` blindly
beyond that).

## Hooks and structs the probe depends on (all UNVERIFIED against 3.300.0.0 until the in-game test passes)

| Used | Where | Risk |
|---|---|---|
| `IModSDK::GetLocalPlayer`, `WorldToScreen` | `IModSDK.h` | Depends on SDK internals. Low. |
| `Functions::GetCurrentCamera` | pattern, scan says it resolves | Low. |
| `Globals::ActorManager`, `NextActorId` | pattern globals, resolve in scan | Medium: `ActorManager` layout. |
| `ZActorManager::m_activatedActors` (0x1F68) | `Glacier/ZActor.h` | **Offset unverified.** |
| `ZActor::m_sActorName` | `Glacier/ZActor.h` | **Offset unverified.** |
| `IActor::IsAlive` (vtable slot 11) | `Glacier/ZActor.h` | **Vtable order unverified.** |
| `ZSpatialEntity::m_mTransform` (0x20) | `Glacier/ZSpatialEntity.h` | **Offset unverified.** |

The `static_assert(offsetof(...))` lines in the SDK headers only prove the header agrees with itself. They say
nothing about the game. Treat them as no evidence.

How wrong offsets show up in this probe:
- Garbage or empty `m_sActorName` strings, or a crash reading them: actor layout wrong.
- Actor count far from what is visible or expected: `m_activatedActors` or `NextActorId` wrong.
- Positions that don't move when NPCs walk, are all identical, or are absurd (> 10,000 m): transform offset wrong.
- Markers off the NPCs while positions look plausible: camera or `WorldToScreen` wrong.
- Alive flag disagrees with a body on the floor: vtable slot wrong.

## Constraints

- Read-only. No writes to any game structure, no calling game functions that change state.
- Touch only: `Mods/AimAssist/**`, and one line in the root `CMakeLists.txt` adding `AimAssist` to `MODS`.
- No new dependencies. No network. No install into the game folder.
- Base commit `a3e3621f`. The `aimassist` branch currently sits on latest upstream plus one local commit
  (`0f446880`, the stub and `build-aim.bat`). Agent 1 re-bases that work onto `a3e3621f` first (see its prompt).

## Done means

- Builds clean in `x64-Release` with no new warnings from the mod's own code.
- Agent 2's findings are fixed or answered in `docs/reviews/actor-camera-probe.md`.
- The user runs the in-game test below, offline, and every check passes. Then, and only then, Agent 0 records the
  offsets as verified.

## In-game test (user, offline, Hitman 1 mission, e.g. Paris or Sapienza)

Agent 1 supplies exact install steps in its report. Nothing is installed by an agent.

1. Start the game offline, load a mission, open the SDK menu, enable the AimAssist probe window.
2. Walk around: player and camera position change. Camera is near the player (a few metres, third-person).
3. Turn the camera: forward vector changes, stays unit length (about 1.0), points where you look.
4. Look at NPCs: markers sit on them. Names are readable words. Nearest-first order matches reality.
5. Walk toward one: its distance falls smoothly in metres.
6. Pacify or kill one (offline, in-game as normal): its row flips to dead.
7. Go back to the main menu and into another mission: no crash, window shows "no player" in between.
8. Press the dump button once, paste the log lines back to Agent 0.

Any failed check means that offset or convention is wrong. Report which one.
