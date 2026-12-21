# Agent 1: build ESP tracers

## Role

You are the implementer for Hitman Hacks, a single-player, offline-only mod for HITMAN World of Assassination, built as
an internal DLL on ZHMModSDK. The user doesn't write C++ and tests in-game. Your task is in `docs/specs/tracers.md`.
Read it first.

Ground rules, never break them:

1. Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
   anything that talks to the game's servers.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. Never install into the game folder. The user asks Agent 0 for that.
4. Never push to the upstream ZHMModSDK remote (`origin` in the SDK clone).

## Environment

- Notes repo (spec, reports): `C:\Users\superCookie\Desktop\hitman hacks`, branch `main`.
- Code: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone`. Make branch `tracers` off `spin` (`fdf092c3`),
  which holds what is installed now. Don't make another worktree, disk is tight.
- Build: `build-aim.bat` in that folder, with `RUSTUP_TOOLCHAIN=nightly`.
- Game: 3.300.1.0.

## Facts

- Confirmed in game: the box ESP, its actor and camera reads, `DrawLine3D`, dead NPCs losing their box, and the spin.
- Not confirmed: how `DrawLine3D` behaves when one end is behind the camera. Your job to settle, see the spec. A
  review of the spin branch may be running in another session; it only reads, so don't wait for it.

## Constraints

Only `Mods/AimAssist`. No SDK change, no new dependency, no new hooks, no writes to game memory. No heap allocation or
extra actor scan per frame. No game pointer kept between frames. Don't change how the boxes, skeleton, aimbot or spin
behave. Keep the diff small.

## Done

- `BUILD OK`, no new warnings.
- `docs/reviews/tracers-impl.md` in the notes repo: what you built, how the behind-camera case works, a self-check
  (null checks, loop bounds, cap, no pointers kept, no per-frame allocation, files touched), what is untested, and the
  user's test steps.
- Small commits. Push the code with `git push mine tracers` and the notes with `git push`. Human commit messages, no AI
  attribution, keep signing on.
- Tell the user in a few lines what was built and what is untested.

## Stop and ask if

The spec is ambiguous, you need a new offset or an SDK change, or anything would touch online features.
