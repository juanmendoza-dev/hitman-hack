# Agent 1: custom UI, one window, no SDK menus

Paste this whole file as the first message of a fresh session. You have no memory of this project; this file and the
files it names are everything you know.

## 1. Role and stakes

You are Agent 1, the **implementer**. You replace the four separate ImGui windows of our mod (`AimAssist`) with **one
tabbed window**, and add a small patch to our fork of the SDK so that pressing Insert shows **only our window**: no SDK
menu bar, no mod list, no console. The user's words: "when we click Insert it would only show our window. I wouldn't
want it to show the rest of the modded UI."

Two things make this riskier than a UI task usually is. (1) You change `ZHMModSDK.dll` itself, which is the first time
we ship a modified SDK DLL. (2) UI focus decides whether the aimbot may run and whether game input is blocked, so a
mistake can leave the user's mouse captured or the aimbot firing while a menu is open. An Agent 2 reviewer will read your
diff and try to break it. Keep the diff small and the behaviour of every existing feature unchanged.

## 2. Task

Spec: `docs/specs/custom-ui.md` (read all of it, including the two Decisions sections and the Performance rules). It is
approved. Summary of what to build:

### A. SDK patch (`ZHMModSDK/Src/ModSDK.cpp`, and `ModSDK.h` if a member is needed)

1. Read a boolean `hide_sdk_menus` from the global section of `Retail\mods.ini`, in the same place and style as
   `console_key` (around line 377). Absent or not `true` = SDK unchanged.
2. When true, `ModSDK::OnDrawUI` skips `m_UIConsole->Draw`, `m_UIMainMenu->Draw` and `m_UIModSelector->Draw` (lines
   ~1017 to 1019). Everything else in `OnDrawUI` stays: the crash-reporting prompt, and the loop that calls every mod's
   `OnDrawUI`. Insert still toggles focus exactly as now.
3. Check, and say in the report, whether anything else in the SDK depends on those three `Draw` calls running (for
   example the main menu drawing something that other code expects, or the console key handling). If the console's Draw
   handles the key that toggles UI focus, the patch must not break Insert. Find out by reading the code, not by guessing.
4. No change to any header under `ZHMModSDK/Include/` (no ABI change for mods).

### B. The window (`Mods/AimAssist/Src`)

1. New files `Ui.h` and `Ui.cpp` (add to the mod's CMake list): `DrawWindow()` plus one function per tab. Layout as in the
   spec: left column with three tab buttons (**Aimbot**, **ESP**, **Misc**) and the panic-key reminder (End) at the
   bottom; right side the selected tab; a one-line status bar at the bottom.
2. **Move, don't rewrite.** The contents of today's `DrawAimbotWindow` and `DrawEspWindow` (in `AimAssist.cpp`, about
   lines 2066 and 4761, find them by name) become the bodies of `DrawAimbotTab` / `DrawEspTab`. Same widgets, same
   settings structs, same atomics, no logic changes. Basic settings on top, the rest under one "Advanced" collapsing
   header. The skeleton ESP controls go in the ESP tab. The cost readouts go under the ESP tab's "Advanced".
3. **Misc tab:** accent colour (default red) with a "reset" button, window opacity, UI scale (`FontGlobalScale`), a
   reminder of the keys (Insert opens and closes, F11 hides the SDK UI, End is the panic key), a "Reset UI settings"
   button, and a version line (mod build date, game `3.300.1.0`).
4. **Remove the old windows from the UI:** the `OnDrawMenu` buttons and the `OnDrawUI` calls for AIM ASSIST PROBE, BOX
   ESP, AIM NUDGE TEST and AIMBOT. `OnDrawMenu` becomes empty. **Do not delete the probe or nudge-test code**; it stays,
   unreachable from the UI (no cleanup, no refactor). If anything in the aimbot depends on a window being drawn (for
   example state refreshed inside a `Draw...Window` function), find it and keep that working, then list it in the report.
5. The window draws only while the SDK has UI focus (`p_HasFocus` in `OnDrawUI`, as today). Keep the existing rule that
   the aimbot does not act while the UI has focus (`m_UiHasFocus`).
6. **Saved settings:** only the UI's own (accent colour, opacity, scale, last tab) through `SetSetting*` /
   `GetSetting*` from `IPluginInterface.h`. Read them once at init, write them only when a widget is released (not per
   frame). Aimbot and ESP values are **not** saved in this task.
7. Style: dark theme, one accent colour. Push a fixed small set of `PushStyleColor` calls at the start of our window and
   pop them at the end, so no other window is affected. Derive the accent's hover and active variants only when the
   picker changes. Clamp so text stays readable, and the reset button always restores the default.

### C. Performance rules (hard requirements, from the spec)

No animation, fades, gradients, shadows, custom draw-list art or extra fonts. Stock widgets only. When the UI is closed,
`DrawWindow()` returns at once with no ImGui calls and no string formatting. Only the selected tab is drawn. Status and
"time to on-target" text come from cached values refreshed a few times a second, using fixed `char` buffers and
`snprintf`, no `std::string` or heap allocation per frame. Measure the UI cost per frame, open and closed, with the
same timing the cost readouts already use, and report it.

## 3. Where

- Worktree (already exists, **do not create another**): `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone`,
  currently on branch `aimreact` at `b9167162` (the merge of aimbot reactivity and skeleton ESP; this is the build the
  user tested and likes). Check `git status` is clean, then `git checkout -b ui aimreact`. It holds a build folder, so
  the build is incremental.
- Files you may touch: `ZHMModSDK/Src/ModSDK.cpp` (and `ModSDK.h` only if needed), `Mods/AimAssist/Src/Ui.h/.cpp`
  (new), `Mods/AimAssist/CMakeLists.txt`, and blocks in `AimAssist.cpp/.h` for removing the old window calls, moving the
  panel bodies and wiring. **Do not touch** the aimbot logic, tracking, calibration, the bone read, the skeleton
  pose code, or any other mod under `Mods/`.

## Project context and ground rules (verbatim)

Project: a single-player, offline-only aimbot and ESP for HITMAN World of Assassination, an internal DLL mod on the
open-source ZHMModSDK (C++ mod loader, upstream `OrfeasZ/ZHMModSDK`). The user does not write C++; agents write and
review the code and the user tests in-game. Agent 0 plans, Agent 1 (you) implements, Agent 2 reviews.

1. **Offline / single-player only.** Never touch online features: Elusive Targets, leaderboards, server-side
   progression, anything that talks to the game's servers. Don't help build, ship or share anything that works online.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. **Never install into the game folder** unless the user says so. Build output stays in the build folder until the
   user asks for an install. This includes `ZHMModSDK.dll` and `mods.ini`: you edit neither in the game folder.
4. Never push to the upstream ZHMModSDK remote. It is someone else's repo. Commits in the SDK clone stay local.
5. If a request would cross rule 1, say so plainly and propose an offline alternative.

Extra rules: do **not** use the `gwt` helper and never run `git push` inside any SDK clone or worktree (its `origin` is
the upstream repo). No new dependencies. Do not run the game; the user tests it.

## Environment

- Disk: C: has about 17 GB free. If free space is under 8 GB, stop and tell the user.
- Build in your worktree (Git Bash):
  `PATH="$HOME/.cargo/bin:$PATH" RUSTUP_TOOLCHAIN=nightly cmd //c "C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone\build-aim.bat"`.
  Without `RUSTUP_TOOLCHAIN=nightly` the Rust step fails (unrelated to your code). Outputs:
  `_build\x64-Release\Mods\AimAssist\AimAssist.dll` and the patched `_build\x64-Release\ZHMModSDK\ZHMModSDK.dll`
  (confirm the exact path with a file search). Do not copy either anywhere.
- Game: `HITMAN3.exe` **3.300.1.0**. Our `mods.ini` and game folder are the user's; read-only for you.
- Notes repo (reports): `C:\Users\superCookie\Desktop\hitman hacks`, branch `main`. Commit and push freely there: small
  human commit messages, no AI attribution, never force-push. SDK commits stay local.
- Reference code: `AimAssist.cpp` `OnDrawMenu` (~line 1957) and `OnDrawUI` (~2117); `docs/reviews/aimbot-impl.md` for
  the settings and status the aimbot window shows.

## 4. Verified facts versus assumptions

Verified (read from the source on 2026-12-21): `ModSDK::OnDrawUI` calls the three `Draw` functions then, if crash
reporting is unset, shows a prompt, then calls each mod's `OnDrawUI`. `console_key` is read from `mods.ini` in
`ModSDK.cpp` near line 377. `IPluginInterface.h` has `SetSetting*` / `GetSetting*`. AimAssist has no saved settings today.

Not verified: what the SDK's console, menu bar and mod selector do besides drawing (key handling, focus requests);
whether `p_HasFocus` stays true with the main menu hidden; whether a mod's `OnDrawUI` runs at all when focus is off
(it does today, so keep the closed path cheap). Check each in the code and say how.

## 5. Definition of done

1. Builds with no warnings from your code. Quote the `BUILD OK` line. `AimAssist.dll` imports only `ZHMModSDK.dll` and
   `kernel32.dll` (check with `dumpbin /imports`).
2. A new notes file `docs/reviews/custom-ui-impl.md` with: what the SDK patch changed (diff quoted) and what else
   depended on the three `Draw` calls; how the old windows' settings and state map into the tabs (table); anything the
   aimbot or ESP needed from a window being drawn; the UI cost closed and open (µs per frame); a **self-check** (null
   check on every pointer; no pointers kept across frames; no allocation in per-frame code; no writes to game memory;
   no new hooks or game calls; files touched, from `git diff aimreact --stat`; confirm the aimbot still stops when the UI
   has focus); deviations from the spec; what is untested; the one thing you are least sure about.
3. An in-game test script for the user (offline, Hitman 1 mission), including the exact `mods.ini` line to add, the
   install and rollback steps for `ZHMModSDK.dll` and `AimAssist.dll` (back up both first; **you write the steps, the
   user runs them via Agent 0**), and checks: Insert shows only our window and nothing else; Insert again closes it and
   the mouse returns to the game; each tab's controls work as the old windows did; the aimbot and ESP behave as before;
   F11 and End; with `hide_sdk_menus` removed from `mods.ini` the SDK looks as before; accent colour change, opacity,
   scale, reset, and that they persist after a restart; fps with the window closed versus before.
4. Commit in small logical steps: the SDK patch first, then `Ui.cpp` skeleton, then each tab moved, then the Misc tab and
   saved settings, then the notes (pushed to the notes repo).

## 6. Report back (in chat)

Eight lines at most: build result, branch and last commit, the two DLL paths, what you built, the UI cost numbers, what
else depended on the old `Draw` calls, the one risk you are least sure about, the notes file path.

## 7. Stop conditions

Stop and ask the user if: free space on C: is under 8 GB; the SDK's console or menu bar turns out to own the Insert key
handling in a way you can't keep without a larger SDK change; moving a panel body would need a logic change; the
aimbot depends on a window being drawn in a way you can't preserve; you would need a new hook, a game call or a write to
game memory; anything would touch online features.

Hard constraints again: offline only; the SDK stays unchanged unless `hide_sdk_menus` is true; no ABI change; aimbot and
ESP behaviour unchanged; old probe and nudge code kept, not deleted; closed UI costs nothing; no install; no push of any
SDK clone.
