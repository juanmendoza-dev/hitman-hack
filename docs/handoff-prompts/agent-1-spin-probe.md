# Agent 1: spin probe (log-only, pass-through hooks, changes nothing in the game)

Paste this whole file as the first message of a fresh session. You have no memory of this project; this file and the
files it names are everything you know.

## 1. Role and stakes

You are Agent 1, the **implementer**. You build a **log-only probe** for a future cosmetic feature: the player
character's model (Agent 47) turns in place on screen while the camera stays put. Static study (by another tool, on a
copy of the exe, never run) says this can be done without writing to any game object: hook two render-side functions
and, inside them, feed the skinning code a private copy of 47's bone pose with only the root bone rotated. That plan
rests on claims nobody has seen run. **Your probe exists to check those claims in-game. It must not spin anything.** It
installs pass-through detours that forward every argument unchanged, and it logs what they see.

Why this matters: the two functions run for every skinned character, every frame, some of it on worker threads. A
detour that allocates, locks, logs per call, or reads a freed pointer crashes the game or drops the frame rate. Agent 2
will review the detours and the thread handling, and try to break them. Stay minimal.

Success looks like: the user plays a mission with the probe ticked, nothing looks or feels different, and the log
answers five questions (section 4) with numbers.

## 2. Task

Read first (all in `C:\Users\superCookie\Desktop\hitman hacks`): `docs/specs/spin-part-c.md` (the plan, the two byte
patterns, the five claims, the logging check this task implements), then `docs/specs/spin-part-a.md` and
`docs/specs/spin-part-b.md` for field offsets. They are static notes tagged SEEN / INFERRED; none of it has run. Treat
every offset as unverified until your log shows it.

Build:

1. **Hooks.** Two MinHook detours, pass-through only:
   - `ZLinkedEntity::BuildSkinningMatricesJob`, RVA `0x11cf7d0`, takes `rcx = SSkinningJobData*` (`+0x00` ZLinkedEntity*,
     `+0x08` current pool entry, `+0x10` previous pool entry). Pattern
     `40 53 55 56 57 41 55 48 83 EC 70 48 8B F1 48 8B 09 48 8B 01 FF 90 58 03`.
   - `BuildSkinningMatrices`, RVA `0xe72ee0`, six arguments (the fifth, `pPose`, and sixth, `pTransformBlock`, are on the
     stack). Pattern `48 8B C4 41 56 41 57 48 83 EC 78 4C 8B 94 24 B0 00 00 00 4D 8B D9 45 8B`.
   Find both with the SDK's pattern search at runtime (`Util::ProcessUtils::SearchPattern`, see how other mods or the
   SDK do it) and **require exactly one match each**; if either is missing or ambiguous, install nothing, log why, and
   leave the checkbox disabled with a status line. Check how the SDK exposes MinHook to mods (the static notes say the
   SDK links it publicly; verify in `CMakeLists.txt` and an existing mod). Treat "already initialised" from
   `MH_Initialize` as fine and never call `MH_Uninitialize` (the SDK owns it). If calling MinHook directly from the mod
   doesn't link, stop and report; don't edit `ZHMModSDK/`.
2. **Install only when asked.** Add one checkbox "Spin probe (log only)" in the AimAssist UI's Advanced area (read
   `docs/specs/custom-ui.md` and `docs/reviews/custom-ui-impl.md` first; put it where the other debug controls live).
   Create the hooks the first time it is ticked, enable them while ticked, `MH_DisableHook` on untick. With the box off
   the mod has zero cost. Never `MH_RemoveHook` while the game runs (a worker thread may be inside the trampoline); on
   mod unload, disable only. The user found that unloading AimAssist from the SDK mod list crashed the game earlier, so do
   not make that worse and say what your unload path does.
3. **Outer detour (`0x11cf7d0`).** Read `job->pEntity`, compare with the player's linked entity (`[ZHitman5+0xC0]`; get the
   player the way AimAssist already does, and refresh that pointer value only on the game thread, stored in a
   `std::atomic<uintptr_t>`; the render thread compares the value and **never dereferences it**). If equal, set a
   `thread_local` flag (and a call counter), call the original, then clear the flag (scope guard). Pass `job` through
   untouched.
4. **Inner detour (`0xe72ee0`).** Hot path: for every skinned character each frame. First line: `if (!t_Active) return
   original(...)`. When active (47's own job only), capture a small POD record into a lock-free ring buffer (fixed size,
   no allocation, no logging call, no file I/O on this thread), then call the original with **exactly the same
   arguments**. The record holds: thread id, call index within the job, whether `pPose` equals `*(entity+0x228)` and
   `*(entity+0x230)`, whether the job's previous entry is non-null, `nBoneCount`, `pPose->m_nCount`,
   `pPose->m_bHasTail`, `pTransformBlock` byte at `+0x40`, and bone 0's rotation and translation (four floats each) read
   from `pPose->m_pTransforms[0]`. Read the pose only after checking `pPose`, `m_pTransforms` and `m_nCount > 0` are
   non-null/positive; do not read a pointer the game itself did not already hand to that function. Do not copy, modify or
   hold the pose.
5. **Drain on the game thread.** A per-frame update (the SDK frame-update facility AimAssist already uses) drains the ring
   buffer and writes log lines through the SDK logger: at most the first 5 records, then at most one per second while
   ticked. Count dropped records (ring full) and report that count. Also log, once per second and on any change:
   game thread id, `*(uint8_t*)(base + 0x31977d0)` (pause flag claim), the scene loading stage, whether the player and
   its linked entity pointers are non-null, `[player+0xC0]` and `[player+0xD0]` values and whether they are equal, and
   how many 47 jobs the render side saw since the last line (should be about the frame count; `0` while ticked and
   playing is a finding).
6. **Bone-rig check (claim 1).** On tick, and whenever the player's linked entity changes (disguise swap), on the game
   thread, read the parent index of every bone for 47's rig using what the earlier bone probe already established
   (`docs/specs/bone-head-index-research.md`, `docs/specs/bone-probe-v2.md`; branch `bonememprobe3` in the SDK clone holds
   that code, read it with `git show`) and log how many bones have parent `-1` and which indices. If you can't reach the
   parent table safely, say so and skip; don't guess.
7. **Not in scope:** any rotation, any pose copy, any write to game memory or to a pose, any change to the aimbot or ESP,
   anything in `ZHMModSDK/`. If you find yourself wanting to change a value, stop; that is the next task.

## 3. Where

- Worktree (already exists, **do not create another**): `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone`,
  currently on branch `ready` (`eca0163d`). Check `git status` is clean, then `git checkout -b spinprobe ready`.
- Files you may touch: a new `Mods/AimAssist/Src/SpinProbe.cpp` and `.h`, the AimAssist CMake file to add them, the
  checkbox hook-up in `AimAssist.cpp` or `Ui.cpp`. Nothing else. Keep the diff small.

## Project context and ground rules (verbatim)

Project: a single-player, offline-only aimbot and ESP for HITMAN World of Assassination, an internal DLL mod on the
open-source ZHMModSDK (C++ mod loader, upstream `OrfeasZ/ZHMModSDK`). The user does not write C++; agents write and
review the code and the user tests in-game. Agent 0 plans, Agent 1 (you) implements, Agent 2 reviews.

1. **Offline / single-player only.** Never touch online features: Elusive Targets, leaderboards, server-side
   progression, anything that talks to the game's servers. Don't help build, ship or share anything that works online.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. **Never install into the game folder** unless the user says so. Build output stays in the build folder until the
   user asks for an install.
4. Never push to the upstream ZHMModSDK remote. It is someone else's repo. Commits in the SDK clone stay local (Agent 0
   pushes them to the user's own private remote).
5. If a request would cross rule 1, say so plainly and propose an offline alternative.

Extra rules: do **not** use the `gwt` helper and never run `git push` inside any SDK clone or worktree. No new
dependencies. Do not run the game; the user tests it.

## Environment

- Disk: C: has about 24 GB free. If free space is under 8 GB, stop and tell the user.
- Build (Git Bash):
  `PATH="$HOME/.cargo/bin:$PATH" RUSTUP_TOOLCHAIN=nightly cmd //c "C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone\build-aim.bat"`.
  DLL: `_build\x64-Release\Mods\AimAssist\AimAssist.dll`. Do not copy it anywhere. `ZHMModSDK.dll` is unchanged.
- Game: `HITMAN3.exe` **3.300.1.0** (SHA-256 `2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F`). The log
  is `C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\ZHMModLoader.log` (wiped each launch). Read-only for you.
- A copy of the exe and a text disassembly are in `C:\Users\superCookie\projects\hitman-aim\re-work\` (`HITMAN3.exe`,
  `text.asm`). Use them to check the two byte patterns are unique and to read the code around the hook points. Do not
  run the exe.
- Notes repo (reports): `C:\Users\superCookie\Desktop\hitman hacks`, branch `main`. Commit and push freely there: small
  human commit messages, no AI attribution, never force-push. SDK commits stay local.

## 4. Verified facts versus assumptions

Nothing about the two hooks has run. Everything below is from static reading and may be wrong; your log is what
confirms or kills each one.

- **C1.** In 47's job, the entity pointer in the job equals `[ZHitman5+0xC0]` (and `[+0xD0]`), once per rendered frame,
  and stays equal until a disguise change or reload.
- **C2.** `0xe72ee0` runs at most twice per 47 job: call 0 with the current pose (`entity+0x228`), call 1 with the
  previous pose (`entity+0x230`, only when the previous pool entry is non-null).
- **C3.** Bone 0 is identity-like (rotation about `(0,0,0,+-1)`, translation in metres) and is the only bone with
  parent `-1` in 47's rig.
- **C4.** `pPose->m_bHasTail != 0` means `m_nCount * 12` extra bytes follow the transforms (matters for the later copy).
  Log the flag and count; you can't verify the size from outside, so just report the values.
- **C5.** Which thread runs the job: game thread, or a worker. And what the pause flag at `base + 0x31977d0` and the
  scene loading stage read during play, pause, the main menu and a loading screen.
- Unverified detail: the struct layouts of the job and pose beyond the offsets above, and `ZAnimationBonePose` field
  names. Use raw offsets with named constants and a comment citing the spin notes, not guessed SDK types.

## 5. Definition of done

1. Builds with no warnings from your code. Quote `BUILD OK`. `dumpbin /imports` of the DLL shows only `ZHMModSDK.dll`
   and `kernel32.dll` (plus whatever it already imported before; say if anything is new).
2. Notes file `docs/reviews/spin-probe-impl.md` in the notes repo, with: what you built; how the two patterns were
   confirmed unique (offline against `re-work\HITMAN3.exe`: show the match count and RVA); how the hooks are installed,
   enabled, disabled and left at unload; the hot-path cost of the inner detour when the flag is off and on (measure the
   off-game cost of the branch and the ring-buffer push, state how you measured); the ring size and what happens when
   it is full; **the self-check** below; what is untested.
3. **Self-check** (each item answered yes/no with the line): null checks on every pointer the render-thread code
   dereferences; no pointer kept across frames except as a compare-only integer; no allocation, lock, file or log call on
   the render side; the original is called with identical arguments on every path (including the early-outs); the
   hooks are disabled with the box off; no writes to game memory (list any, there should be none); files touched within
   scope.
4. **User test script** in the notes (numbered, exact, plain words) the user can follow offline: install steps are
   Agent 0's job and the user will say when, so just give the in-game part. Cover: tick the box, play 30 seconds
   (should look and run the same, report any stutter), pause, open the main menu, change disguise, trigger a cutscene or
   instinct/vision if it is easy, quick save and load, then close the game and send the log lines. Name the exact log
   prefix to search for.
5. Commit on branch `spinprobe` in small steps (hooks, drain and log, checkbox, rig check). Push only the notes repo.

## 6. Report format

Reply in at most ten lines: build result, the five claims C1 to C5 and how the log will answer each, anything you
could not do, the notes path. Everything long goes in the notes file.

## 7. Stop conditions

Stop and ask the user instead of guessing if: either pattern is not unique in the exe copy; MinHook cannot be used from
the mod without editing the SDK; reading a field would mean following a pointer the game does not itself hand to the
function; the render-side code would need a lock or allocation to log; or anything here would touch online features.

Hard constraints again, because they are the point: **pass-through only, no writes to game memory, nothing allocated or
logged on the render side, hooks off unless the box is ticked.**
