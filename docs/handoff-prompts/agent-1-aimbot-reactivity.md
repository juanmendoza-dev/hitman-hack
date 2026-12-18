# Agent 1: aimbot reactivity (faster re-lock on the next NPC)

Paste this whole file as the first message of a fresh session. You have no memory of this project; this file and the
files it names are everything you know.

## 1. Role and stakes

You are Agent 1, the **implementer**. You improve how fast the aimbot (`Mods/AimAssist`) gets onto the head after a
press, without making it less safe. The code replaces the look input values the game receives, every frame, while the
user holds right mouse, so a bug can spin the camera. An Agent 2 reviewer will read your diff and try to break it.

The user's in-game test of the head-bone build (2026-12-17): accuracy is now very good ("genuinely, I love it"). One
complaint: **sometimes, not always, it is slow to react.** Example: kill one NPC, another is walking around, press
right mouse again, and it takes noticeably longer to reach the head than usual, but it does land on the head. They want
it more reactive. Offline single-player, Hitman 1 mission.

## 2. Task

Find out **why** the lock is sometimes slow and fix the causes that are safe to fix. Do not guess: add measurement
first, then reason from numbers and from the code.

Suspects to check (from the user's description and the code history; confirm or rule out each, with line numbers):

1. **The head-bone ramp and the fallback path** (report section 15.4: back to the bone only after 4 good reads in a
   row, 3 m/s ramp; a failed read holds the last point 3 frames, then falls back to foot + head height). On a fresh
   lock of a walking NPC, does the aim start on the fallback point or on a ramp, so the crosshair first goes to the
   wrong place and then glides? Does a new lock seed the bone point immediately (section 15, "lock frame seed")?
2. **The calibration cache** (gain / first-press timing, tests H1 and H2 of report 13.10): is a press slower when the
   cache is dropped (scene change, FOV change, weapon change), and does that happen more than it should?
3. **Lock speed, soft start, stops** (report sections 13 and 14): the speed limit, the first-frames ramp, the
   "turned the wrong way at the start" stop, the camera-jump check, the 3-frame hold after a re-lock. Does anything cap
   the turn speed lower than the Lock speed slider says for a target that is far off axis or moving?
4. **Candidate choice at press time**: the FOV cone and the pick rule. Does the aimbot sometimes pick a different NPC
   first (a nearer or more central one, a corpse not yet removed, one behind a wall) and only then end up on the
   walking one? The user said the lock lands on the right head, just late.
5. **Lead** (default 1 after the tracking build) and **Auto switch** (retarget delay): does a retarget delay add a pause
   after a kill? What is the default and is it longer than it needs to be?
6. The **head bone read gating** (at most 16 candidates per frame, last good point held): can a candidate go unread
   for several frames so its first aim point is the stale or fallback one?

## 3. What to build

- **Measurement first (cheap, always on, no per-frame allocation):** a "time to on-target" readout for each press: frames
  and milliseconds from the press (or retarget) to the first frame the crosshair is within a small angle of the head
  (say 1 degree, make it a named constant), whether the aim point at that moment was bone or fallback, and the angle
  at the press. Keep the last 10 presses in a ring buffer shown in the AIMBOT window and in the existing "Dump aimbot
  result to log" output (`[AimAssist]` lines). This lets the user paste real numbers back.
- **Fixes** for the causes you can confirm from the code and the model. For each, state the old and new behaviour and
  a number (for example "the first 4 frames used the fallback point, now 0"). Plausible fixes (only if confirmed):
  seed the bone point on the lock frame; start the turn at full allowed speed with no extra ramp when the target is
  far; shorten or remove a retarget delay default; keep a recently valid cache across harmless changes. Any
  new tuning value is a named constant or a slider with the old behaviour reachable.
- **Do not weaken a safety stop** (growth stop, total-turn cap, camera-jump check, oscillation stop, look input not
  consumed, panic key End, stale delta expiry of 50 ms, user gets the mouse back at once on release / toggle off /
  menu). If a fix needs one to be relaxed, stop and ask the user.
- Extend the scratch model (`tools/` in the notes repo, as in `tools/headbone/`) to compare time-to-on-target before and
  after your change for: a standing NPC at 10 m, a walking NPC (1.5 m/s), a running one (4 m/s), a retarget after a kill
  with 1, 3 and 10 NPCs. Quote the table in the report.

## 4. Where

- Worktree (already exists, do not create another): `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone`,
  currently on branch `headbone` (`98b194cb`). Create your branch there: `git checkout -b aimreact headbone`. Check
  `git status` is clean first.
- Your files: aimbot code in `Mods/AimAssist/Src/AimAssist.cpp` / `.h`. **Do not edit `BoneRead.cpp/.h`** (the sibling
  agent extends them for the skeleton ESP); if you need a change there, describe it in the report instead.

## Project context and ground rules (verbatim)

Project: a single-player, offline-only aimbot and ESP for HITMAN World of Assassination, an internal DLL mod on the
open-source ZHMModSDK (C++ mod loader, upstream `OrfeasZ/ZHMModSDK`). The user does not write C++; agents write and
review the code and the user tests in-game. Agent 0 plans, Agent 1 (you) implements, Agent 2 reviews.

1. **Offline / single-player only.** Never touch online features: Elusive Targets, leaderboards, server-side
   progression, anything that talks to the game's servers. Don't help build, ship or share anything that works online.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. **Never install into the game folder** unless the user says so. Build output stays in the build folder until the
   user asks for an install.
4. Never push to the upstream ZHMModSDK remote. It is someone else's repo. Commits in the SDK clone stay local.
5. If a request would cross rule 1, say so plainly and propose an offline alternative.

Extra rules: do **not** use the `gwt` helper and never run `git push` inside any SDK clone or worktree (its `origin` is
the upstream repo). No new dependencies. Reads of game memory only through the checked helpers already in
`Mods/AimAssist` (cheap page check, bulk copies; **no `VirtualQuery` per read**, that was a lag bug). Never call the
game's own head lookup at RVA `0x10FD0B0` (null deref on a miss). Do not run the game; the user tests it.

## Parallel work: stay in your lane

Three things happen at the same time on three branches, all off `headbone` (`98b194cb`): (a) this task, (b) a
sibling Agent 1 doing either the skeleton ESP (new files `SkeletonEsp.*`, and `BoneRead.*` additions) or aimbot
reactivity (aimbot code in `AimAssist.cpp`), (c) Agent 0 designing a new UI that will later replace the panels. The
user merges the branches afterwards. To keep merges clean:

- Keep your edits in your own files or in clearly separate blocks of `AimAssist.cpp` / `AimAssist.h`. No reformatting,
  no renames, no moving code, no refactors of code you do not need.
- Do not restructure the existing ImGui panels (the new UI will replace them). Add new controls to the existing panel
  in the existing style, in one small block each, so they are easy to move.
- Before your last commit run `git diff headbone --stat` and say in the report which files you touched.

## Environment (common)

- Disk: C: has about 17 GB free. **Do not create a new worktree.** Use the existing one named below (it already holds a
  build, so the build is incremental). If free space is under 8 GB, stop and tell the user.
- Build in your worktree (Git Bash), replacing `<WT>` with your worktree path:
  `PATH="$HOME/.cargo/bin:$PATH" RUSTUP_TOOLCHAIN=nightly cmd //c "<WT>\build-aim.bat"`. Without
  `RUSTUP_TOOLCHAIN=nightly` the Rust step fails (unrelated to your code). DLL:
  `<WT>\_build\x64-Release\Mods\AimAssist\AimAssist.dll`. Do not copy it anywhere.
- Game: `HITMAN3.exe` **3.300.1.0**, PE timestamp `0x6B128685`.
- Notes repo (reports): `C:\Users\superCookie\Desktop\hitman hacks`, branch `main`. Commit and push freely there: small
  human commit messages, no AI attribution, never force-push. SDK commits stay local.
- Read `docs/reviews/aimbot-impl.md` sections 14 and 15 (fight tracking, head bone) for how the current code works.

## 5. Definition of done

1. Builds with no warnings from your code. Quote the `BUILD OK` line. The DLL imports only `ZHMModSDK.dll` and
   `kernel32.dll` (check with `dumpbin /imports`).
2. A new section **16. Aimbot reactivity** in `docs/reviews/aimbot-impl.md`: the measurement added, the diagnosis (each
   suspect confirmed or ruled out, with line numbers and numbers), every fix with old and new behaviour, the before/after
   table from the model, every code path where the game gets a value other than the user's (changed or not), cost per
   frame, a **self-check** (null check on every pointer; loops bounded; no pointers kept across frames; no allocation
   in per-frame code; no writes to game memory; no new hooks or game calls; every safety stop still fires, listed one
   by one with its line number; files touched), deviations, what is untested, the one thing you are least sure about.
3. A short in-game test script for the user (offline): the "time to on-target" readout for standing, walking and
   running NPCs, a kill then a new press on a walking NPC (the user's case), 10 presses to fill the ring buffer, what to
   paste back. Install is not yours to do.
4. Commit in small logical steps (local SDK commits; notes pushed to the notes repo).

## 6. Report back (in chat)

Eight lines at most: build result, branch and last commit, DLL path, the diagnosis in one line per suspect, what you
changed, the before/after numbers, the one risk you are least sure about, the path of the notes section.

## 7. Stop conditions

Stop and ask the user if: free space on C: is under 8 GB; the fix needs a safety stop relaxed; you would need a new
hook, a game call or a write to game memory; the cause turns out to be something the model cannot show and needs an
in-game measurement first (then deliver the measurement build only and say so); anything would touch online features.

Hard constraints again: offline only, every safety stop kept, the user always gets the mouse back at once, no
`VirtualQuery` per read, never call `0x10FD0B0`, do not edit `BoneRead.*`, do not touch other worktrees or the main
clone, never push an SDK clone, no install.
