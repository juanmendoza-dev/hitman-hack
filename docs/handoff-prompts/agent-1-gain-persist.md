# Agent 1: keep the look gain between scenes and sessions (no calibration twitch on the first press)

Paste this whole file as the first message of a fresh session. You have no memory of this project; this file and the
files it names are everything you know.

## 1. Role and stakes

You are Agent 1, the **implementer**. You change the aimbot so the user can tick "Aimbot on" and press right mouse and it
locks straight away, with **no calibration twitch**. Today the aimbot measures the look gain (degrees the camera turns per
unit of look input) with a short pulse on the first press of every scene, and again whenever the cache is dropped. The
user's words: "fix the aimbot so it doesn't have to look for the mouse movements every time, and the user is able to just
tick the button and it's ready to go."

The risk: the gain decides how big the aimbot's mouse-look input is. A stale or wrong stored gain makes the camera turn
too far or the wrong way for a few frames. The existing safety stops (turned the wrong way, gain no longer fits, growth
stop, view shook) already catch that and drop the cache, and you must keep every one of them working on a stored gain.
An Agent 2 reviewer will read your diff and try to break it.

## 2. Task

1. **Find out what the gain depends on, from evidence, before designing.** Candidates: the two look slots
   (`m_HorizontalSlot`, `m_VerticalSlot`), the render FOV (the cache already drops when FOV changes by more than
   `c_GainCacheFovTolerance`, review item A1), the user's in-game mouse sensitivity setting, `u_ref`, frame rate. Sources:
   `docs/reviews/aimbot-impl.md` (sections 3, 13, 14, 16: the calibration, `GainCache`, the stops), the log
   `docs/logs/2026-12-16-nudge-test-ZHMModLoader.log` (gain about -0.06 deg per unit was seen), the code
   (`GainCache` in `AimAssist.h`, `DropCachedGain`, `StepCalibration`, the cache checks near `AimAssist.cpp` lines
   3613, 3727, 4221, 4416 to 4440), and, if useful, how the SDK's `ZInputAction::Analog` hook scales values. State in
   your report what you verified and what you could not. If the data shows the gain differs between scenes or sessions
   in a way no key you can read explains, **stop and tell the user** (see section 7).
2. **Keep the cache across scene loads.** Today `DropCachedGain("dropped: new scene")` runs on `p_Frame.m_SceneCleared`.
   Change that only as far as step 1 supports: the slots may be re-resolved per scene (re-check them against the stored
   key instead of assuming), and the cache must still drop when its key no longer matches.
3. **Save the last good measurement to disk and load it at startup.** Use the SDK settings calls
   (`SetSetting*` / `GetSetting*` in `ZHMModSDK/Include/IPluginInterface.h`), which store to `Retail\mods\AimAssist.ini`,
   the same mechanism the UI settings use (see `Ui.cpp`). Store the gain for each axis, the render FOV it was measured at,
   the slot identity (names or indices, whichever is stable across launches; verify), and the game build
   (`3.300.1.0`) so a game update discards it. Write only when a measurement is accepted (not per frame). On load,
   validate: finite, non-zero, plausible magnitude, build matches; anything else is ignored (treated as no cache).
4. **First use ever** (no file, or an invalid one): behave exactly as today (one calibration), then save. A stored gain
   that fails its first use (any existing stop that drops the cache) is dropped and **deleted from the file**, so a bad
   value can't repeat on the next launch.
5. **Readout.** The aimbot tab already shows where the gain came from (`m_GainSource`, cache note). Add one more source
   text: "loaded from file" (and the note when a stored gain is rejected, with the reason). No new window.
6. **Optional, only if step 1 shows it is safe and simple:** a gain stored per FOV so scoping in and out doesn't trigger a
   re-measure. If it needs a model of how gain scales with FOV that you cannot verify from data, **do not build it**; keep
   the current drop-on-FOV-change and say so.
7. **Not in scope:** saving any other aimbot or ESP setting, the UI layout, the tracking and lead logic, the stops'
   thresholds, the bone read. Do not change when the aimbot writes input or how much, other than using a stored gain in
   place of a measured one.

## 3. Where

- Worktree (already exists, **do not create another**): `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone`,
  currently on branch `ui` at `94265779` (the build the user has installed). Check `git status` is clean, then
  `git checkout -b gaincache ui`. It has a build folder, so the build is incremental.
- Files you may touch: `Mods/AimAssist/Src/AimAssist.cpp/.h` (cache and calibration blocks, init, the readout text),
  `Ui.cpp` only for the one new source text if it is rendered there. Nothing in `ZHMModSDK/`. No other mods.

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
the upstream repo). No new dependencies. Do not run the game; the user tests it. The settings file is written through the
SDK's settings calls only, never by opening files yourself.

## Environment

- Disk: C: has about 17 GB free. If free space is under 8 GB, stop and tell the user.
- Build (Git Bash):
  `PATH="$HOME/.cargo/bin:$PATH" RUSTUP_TOOLCHAIN=nightly cmd //c "C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone\build-aim.bat"`.
  DLL: `_build\x64-Release\Mods\AimAssist\AimAssist.dll`. Do not copy it anywhere. `ZHMModSDK.dll` is unchanged by this
  task.
- Game: `HITMAN3.exe` **3.300.1.0**.
- Notes repo (reports): `C:\Users\superCookie\Desktop\hitman hacks`, branch `main`. Commit and push freely there: small
  human commit messages, no AI attribution, never force-push. SDK commits stay local.

## 4. Verified facts versus assumptions

Verified: the cache lives in `GainCache` (yaw, pitch, both slots, note, render FOV); it is dropped on a new scene, on a
FOV change over tolerance, and by each stop listed in the comment above `StepTracking`; a calibration is not kept if the
user's mouse moved or a shot came within 1 s; the first press of a scene waits for the aim-in camera move to settle only
when there is no cache. The hard lock replaces the user's look value while locked.

Not verified (you must check, and say how): whether the gain is the same across scenes and launches for the same FOV and
sensitivity; whether the slot indices or names are stable across launches; whether the gain depends on the in-game
sensitivity setting and whether the mod can read that setting; what a stored gain does on the very first frames before the
render FOV is known.

## 5. Definition of done

1. Builds with no warnings from your code. Quote `BUILD OK`. `dumpbin /imports` shows only `ZHMModSDK.dll` and `kernel32.dll`.
2. A new notes file `docs/reviews/gain-persist-impl.md`: what the gain depends on and the evidence; the stored key and
   file layout; every place a stored gain is validated or dropped (table: condition, action, file touched); how each
   existing stop still works on a stored gain; a **self-check** (null check on every pointer; no pointers kept across
   frames; no allocation in per-frame code; file written only on an accepted measurement, never per frame; no writes to
   game memory; no new hooks; files touched from `git diff ui --stat`); deviations; what is untested; the one thing you
   are least sure about.
3. An in-game test script (offline, Hitman 1 mission): delete `Retail\mods\AimAssist.ini`'s gain entries (say exactly
   which), first press calibrates and saves; quit and relaunch, tick Aimbot on, first press locks with no twitch and the
   readout says "loaded from file"; load a different mission and press, no twitch; change the in-game mouse sensitivity
   and see what happens (expected: a stop or a re-measure, and the file entry dropped or replaced); scope in and out;
   what the dump shows; what to paste back.
4. Commit in small logical steps (local SDK commits; notes pushed to the notes repo).

## 6. Report back (in chat)

Eight lines at most: build result, branch and last commit, DLL path, what the gain depends on, what is stored, how a bad
stored gain is handled, the one risk you are least sure about, the notes file path.

## 7. Stop conditions

Stop and ask the user if: free space on C: is under 8 GB; the evidence shows the gain varies in a way you can't key on
(then say so and propose the alternative: a silent measurement at tick time, which twitches once per scene); the slots
can't be matched across launches; you would need to change what or how much the aimbot writes, a new hook or a game
call; anything would touch online features.

Hard constraints again: offline only; every existing stop keeps working on a stored gain; a bad stored gain is deleted,
never reused; no per-frame disk writes; no change to tracking, lead, thresholds or the UI layout; no install; no push of
any SDK clone.
