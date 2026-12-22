# Agent 1: recoil control with head hits

## Role

You are the implementer for Hitman Hacks, a single-player, offline-only mod for HITMAN World of Assassination, built as
an internal DLL on ZHMModSDK. The user doesn't write C++ and tests in-game. Build the whole feature below in one go.

Ground rules, never break them:

1. Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
   anything that talks to the game's servers.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. Never install into the game folder. The user asks Agent 0 for that.
4. Never push to the upstream ZHMModSDK remote (`origin` in the SDK clone).

## Read first

- `C:\Users\superCookie\Desktop\hitman hacks\docs\specs\recoil.md`: what to build and when it is done.
- `PROJECT.md` in the same repo, latest entries.
- `docs/reviews/aimbot-impl.md` (large: search it for `recoil`, `eIAKBMShoot`, grace).

## Environment

- Code: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone`. Make branch `recoil` off `perf` (`fe64d6ff`).
  No new worktree. About 22 GB free on C:.
- Build: `build-aim.bat` in that folder, with `RUSTUP_TOOLCHAIN=nightly`.
- Game: `C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail\HITMAN3.exe`, 3.300.1.0 (SHA-256
  `2856380E...F24F8F`). Read it only, and analyse a copy.
- `perf` has not been reviewed by Agent 2 or run in the game.

## Verified and not verified

Seen in the source (not in the game):

- `Hooks.h` declares `ZHM5WeaponRecoilController_RecoilWeapon`, `ZHitmanMorphemePostProcessor_UpdateWeaponRecoil`,
  `ZHM5ItemWeapon_FireProjectiles` and `ZHM5ItemWeapon_IsFiring`.
- `Mods/Player/Src/Player.cpp` (about line 661 on) uses them for no recoil (calls the original, zeroes `m_vRecoil`),
  super accuracy (zeroes `m_fPrecisionFactor` after firing) and rapid fire. It shows how to check the weapon belongs
  to 47. Note that it sets precision *after* the original call, so the first shot may not be covered.
- The aimbot turns the camera by changing look input values, and reads `eIAKBMShoot` read-only.

Not verified, check each one you use and say how:

- Offsets: `ZHM5WeaponRecoilController::m_vRecoil` (0x48), `m_vAccumlatedRecoil` (0x50),
  `ZHM5ItemWeapon::m_fPrecisionFactor` (0x94C), `m_tLastShootTime` (0x940), `m_pOwner`.
- That these hook patterns resolve on 3.300.1.0, and what each function does. Units of `m_vRecoil` are unknown.
- **How a bullet gets its direction. Nobody has looked.** "Always hit" depends on it. Find it by static analysis
  (`FireProjectiles` and what it calls) before designing that mode. Reading the camera is only inferred
  (`docs/specs/spin-part-b.md`).
- Whether the Player mod is enabled in the user's `Retail\mods.ini`. If both mods hook the same function, say what
  happens.

## The task

Follow the spec. Points that need your judgement:

- **Slider above 50** must give a Desert Eagle kick on weak guns too, so a plain multiplier may not be enough. Say
  which values you chose and put them in one place so they can be tuned after the in-game test.
- **Always hit:** prefer changing the direction of the one shot being fired over moving the camera for a frame. State
  coordinate conventions and units, and show the derivation. Handle shotguns and other multi-projectile weapons, or
  say that they are excluded. Walls must still block.
- **Wait:** holding a shot back must not leave the trigger stuck, eat ammo, or fire on its own later without a click.
- **The aimbot's safety stops** react to the camera moving on its own. A large recoil kick must not trip them or spoil
  the stored gain. The old grace times assumed a small, guessed recoil.
- Edge cases, all must fall back to normal game behaviour: no target, target dies mid-burst, head read fails, no
  weapon, weapon switched, null owner or camera, pause, menu, loading, cutscene, panic key.

## Constraints

- `Mods/AimAssist` and `tools/` only. An SDK change (such as a new hook) only if there is no other way, in its own
  commit, listed in the report.
- No new dependencies. No network use. Keep the diff small.
- No game pointers kept across frames. No allocation, lock wait or logging inside a hook on a hot path.
- Every write to game memory is listed and justified, with its bounds and NaN checks.
- With slider 50 and the aimbot off, shooting is exactly as without the feature.

## Done

- `BUILD OK`, no new warnings, old off-game tests pass, new ones for the maths you can test off-game.
- `docs/reviews/recoil-impl.md`: what each hook does, offsets and how each was checked, writes to game memory,
  **self-check** (null checks on each pointer, loop bounds, no pointers across frames, no per-frame allocation, files
  within scope), what is untested, and a short in-game test script built on the spec's six checks. Make wrong offsets
  show up visibly or in the log in that test.
- Small commits. Push the code with `git push mine recoil` and the notes with `git push`. Human commit messages, no AI
  attribution, keep signing on.
- Tell the user in a few lines what works on paper, what is unproven, and the DLL's SHA-256.

## Stop and ask if

You can't find a way to steer the bullet that you would trust (then finish the slider and Wait mode, leave Always hit
greyed out, and explain), an offset can't be checked, or anything would touch online features.

Offline only, and never install into the game folder.
