# Agent 1: tick the aimbot box and it is ready (no "Find look inputs", no u_ref step)

Paste this whole file as the first message of a fresh session. You have no memory of this project; this file and the
files it names are everything you know.

## 1. Role and stakes

You are Agent 1, the **implementer**. You finish the "tick and go" work. The previous task (`gaincache`, notes in
`docs/reviews/gain-persist-impl.md`) saves the look gain to disk, so the first press no longer twitches. But the Aimbot
checkbox is still greyed out on every launch until the user ticks "Find look inputs" and moves the mouse sideways, because
the box needs two things the mod only learns by watching the game's input calls:

1. the **two look names** (`eIAKBMLookHorizontal`, `eIAKBMLookVertical`) as slots in our table, filled by the
   `ZInputAction::Analog` detour, which returns at once unless "Find look inputs" is on or a look output is live;
2. **u_ref**, the typical per-frame size of a slow sideways mouse move, measured only while "Find look inputs" is on and
   the user is moving the mouse (30 moving frames minimum).

The user's words: "the user is able to just tick the button and it's ready to go." Make that true: after the first ever
measurement, a fresh launch needs nothing but ticking **Aimbot**. On the very first run ever (nothing stored), ticking the
box must also work, and ask for nothing more than moving the mouse sideways a little.

The risk is the same as the gain task: u_ref bounds how much look input the aimbot may inject per frame, and the
calibration pulses are 0.5 x u_ref. A stale or wrong stored u_ref makes pulses and turns too big or too small for a few
frames. Existing stops must keep working. An Agent 2 reviewer will read your diff and try to break it, together with the
`ui` and `gaincache` diffs.

## 2. Task

1. **Read first:** `docs/reviews/gain-persist-impl.md` (what is stored and how, the key, validation, the drop rules),
   `docs/specs/aim-apply-research.md` section on u_ref (about line 136), and in `AimAssist.cpp`: the `ZInputAction_Analog`
   detour (about line 2600), `HarvestLookInputs`, `ChooseDefaultName`, `AddURefSample`, and the Aimbot controls
   (`DrawAimbotControls`, the `s_IsReady` test at about line 4981). Note that slot numbers change between launches;
   names are the stable key (the gain task already found this).
2. **Look names without the user.** When the Aimbot box is ticked, make the detour record names so the two default names
   get their slots and `ChooseDefaultName` picks them, with no "Find look inputs" tick and no combo boxes. Cost matters: the detour runs on every
   analog input call every frame. Keep its early return when the box is off. When on, the work per call must stay a name
   copy and a compare, with no allocation and no ImGui. Say in the report what it costs per call and per frame, and how you
   know. If the user picks other names in the (advanced) combos, that choice still wins.
3. **u_ref.** Add it to the stored data (extend the existing `[gain]` line, or a sibling key; your design, bump the
   version tag if the format changes, and keep rejecting anything unrecognised). On load, validate it the way the gain is
   validated (finite, > 0, plausible range you justify from the logged values; bad = ignored and deleted).
   - A valid stored u_ref makes the aimbot ready without a measurement.
   - While the box is ticked and the aim key is **not** held, keep sampling u_ref passively from the user's normal mouse
     moves (the existing 128-sample median and the "horizontal dominates vertical" rule). Once the live median has its 30
     samples it replaces the stored value in use, and is saved (write once when the change is more than a few percent,
     never per frame).
   - **Think about what u_ref does** (it caps injected input, sizes the calibration pulses and the lock loop) and say what
     happens if the stored value is much bigger or smaller than the user's real slow-move size, and whether an existing
     stop catches it. If a stored u_ref could produce a turn that no stop catches in a few frames, add the cheapest safe
     guard (for example: on a press using a stored u_ref with no live samples yet, scale the calibration pulses down) and
     explain it. Do not change thresholds of existing stops.
4. **The checkbox.** The Aimbot box is enabled whenever the aim key is bound. Ticking it with nothing stored and no look
   names seen yet is allowed: it arms recording, the status line says what is missing in plain words ("move the mouse
   sideways a little, then hold right mouse"), and the aimbot does nothing until the names and u_ref exist. No
   greyed-out box, no "Find look inputs" step. Keep the old Look-inputs controls in the aimbot tab's Advanced section
   unchanged for debugging (the nudge test and the dump use them). Keep the panic key and the rule that the aimbot never
   acts while the UI has focus.
5. **Sampling and the detour while ticked** must not disturb a press: u_ref sampling already freezes while the aim key is
   held and while the nudge test is on. Keep both.
6. **Readout:** the aimbot tab's status shows where u_ref came from ("stored", "measured live N frames") and the names
   state. Reuse the existing readout lines; no new window.
7. **Not in scope:** the aimbot's tracking, lead, bone read, thresholds, the UI layout beyond this checkbox and its status
   text, saving any other setting, the nudge test's own workflow.

## 3. Where

- Worktree (already exists, **do not create another**): `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone`,
  on branch `gaincache` at `9374c8dd`. Check `git status` is clean, then `git checkout -b ready gaincache`. It has a build
  folder, so the build is incremental.
- Files you may touch: `Mods/AimAssist/Src/AimAssist.cpp/.h` (detour gate, harvest, u_ref, stored data, checkbox and status
  text), `Ui.cpp` only if the checkbox or status line is rendered there. Nothing in `ZHMModSDK/`. No other mods.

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
dependencies. Do not run the game; the user tests it. The settings file is written through the SDK's settings calls only.

## Environment

- Disk: C: has about 17 GB free. If free space is under 8 GB, stop and tell the user.
- Build (Git Bash):
  `PATH="$HOME/.cargo/bin:$PATH" RUSTUP_TOOLCHAIN=nightly cmd //c "C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone\build-aim.bat"`.
  DLL: `_build\x64-Release\Mods\AimAssist\AimAssist.dll`. Do not copy it anywhere. `ZHMModSDK.dll` is unchanged.
- Game: `HITMAN3.exe` **3.300.1.0**. Stored settings file: `Retail\mods\aimassist.ini` (read-only for you).
- Notes repo (reports): `C:\Users\superCookie\Desktop\hitman hacks`, branch `main`. Commit and push freely there: small
  human commit messages, no AI attribution, never force-push. SDK commits stay local.
- You have an off-game harness habit from the gain task (parser and ini round trip). Do the same for the new stored
  field's parser and bounds.

## 4. Verified facts versus assumptions

Verified (read 2026-12-21): the Aimbot box is disabled unless both names are Ready slots, different, and `m_URef > 0`
(`s_IsReady`). `m_URef` is only fed by `AddURefSample` from `HarvestLookInputs` while "Find look inputs" is on, the nudge
test is off and the aim key is not held. The detour returns at once when "Find look inputs" is off and no look output is
live. The two default names are `eIAKBMLookHorizontal` and `eIAKBMLookVertical`, seen in the 2026-12-16 nudge log. The
gain is stored by name, because slots change between launches.

Not verified (check, say how): that the names are the same every launch (the log shows them once); whether the detour
sees the look names while the user only moves the mouse in the world with the panel closed; how large u_ref is in the
logged runs and how much it varies between sessions or with the in-game sensitivity setting; whether recording names
while the box is ticked changes any game behaviour (it must not).

## 5. Definition of done

1. Builds with no warnings from your code. Quote `BUILD OK`. `dumpbin /imports` shows only `ZHMModSDK.dll` and `kernel32.dll`.
2. A new notes file `docs/reviews/aimbot-ready-impl.md`: what the checkbox needed and how each need is now met; the stored
   u_ref format, validation and drop rules (table: condition, action, file touched); the detour cost with the box ticked
   versus unticked; what happens with a wrong stored u_ref and which stop catches it, and any guard you added; a
   **self-check** (null check on every pointer; loops bounded; no pointers kept across frames; no allocation in per-frame
   code; file written only on a changed accepted value, never per frame; no writes to game memory; no new hooks; files
   touched from `git diff gaincache --stat`); deviations; what is untested; the one thing you are least sure about.
3. An in-game test script for the user (offline, Hitman 1 mission, with exact steps), including: fresh state (which lines to
   delete from `aimassist.ini`) then launch, tick Aimbot with nothing stored, read the status, move the mouse sideways, hold
   right mouse: it locks (this is the one-time setup); quit and relaunch, tick Aimbot, hold right mouse at once: it locks
   with no twitch and no "Find look inputs"; load another mission and repeat; change the in-game mouse sensitivity and see
   what happens; a deliberately wrong stored u_ref (say how to edit the file) and what the aimbot does; fps with the box
   ticked and unticked; what the dump shows; what to paste back.
4. Commit in small logical steps (local SDK commits; notes pushed to the notes repo).

## 6. Report back (in chat)

Eight lines at most: build result, branch and last commit, DLL path, how the names and u_ref are obtained now, what is
stored, the detour cost, how a bad stored u_ref is handled, the one risk you are least sure about, the notes file path.

## 7. Stop conditions

Stop and ask the user if: free space on C: is under 8 GB; the look names turn out not to be stable or not seen without
"Find look inputs" (then propose the alternative); u_ref varies so much between launches that a stored value would be
unsafe and no cheap guard fixes it; ticking the box would need a new hook, a game call or a write to game memory; the
detour's cost with the box ticked is more than a name copy and a compare per call; anything would touch online features.

Hard constraints again: offline only; every existing stop keeps working with stored values; a bad stored value is deleted,
never reused; no per-frame disk writes; no allocation in the detour or per-frame code; the aimbot does nothing while names
or u_ref are missing; no change to tracking, lead or thresholds; no install; no push of any SDK clone.
