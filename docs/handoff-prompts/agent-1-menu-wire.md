# Agent 1: put the new menu in the game

You are Agent 1, the implementer (Opus 5.6, extra high) on Hitman Hacks: an offline-only mod for HITMAN World of
Assassination, built on ZHMModSDK. The user doesn't write C++. They approved a new menu in the desktop preview and
want it in the game. You wire it into `Mods/AimAssist` and build it. You don't install it.

## Ground rules

- Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
  anything that talks to the game's servers.
- No game-file or save modification outside the SDK's normal mod mechanism.
- Never install into the game folder.
- Never push to the upstream ZHMModSDK remote. Never commit mod source in the SDK clone.

## Where things are

- Repo: `C:\Users\superCookie\Desktop\hitman hacks`, branch `main`. Read `PROJECT.md`, "Where the code lives". If
  another agent session is working in this repo, use `gwt new menu-wire` and land it when green.
- Build: `build-aim.bat` (never installs; output in the SDK clone's `_build\x64-Release`).
- Tests: `tools\lab\run.bat`, `tools\menu-preview\build.bat`, `menu_preview.exe --test`.
- Game 3.300.1.0.

## Read first

1. `docs/reviews/menu-design-impl.md`, "Wiring it in". This is the step list. Check it against the code; it was
   written by the session that drew the menu and nothing in it has been run.
2. `docs/specs/menu-redesign.md`.
3. `Mods/AimAssist/Src/Menu.h` (the contract), `Ui.cpp`, `Ui.h`, `Spin.cpp` (`SetTicked`, `DrawBox`),
   `AimAssist.cpp` (`DrawEspControls`, `DrawSkeletonControls`, `DrawAimbotControls`, `OnDrawUI`).
4. `tools/menu-preview/fake_game.h` and `preview.cpp`: a working caller of `Menu::Draw`.

## Task

Steps 1 to 5 of "Wiring it in": `DrawWindow` fills a `Menu::Model`, calls `Menu::Draw`, applies only what
`Model::Changed` reports. Remove the old tabs and draw functions. Then:

- **Chams rows are left out of the game build.** They would do nothing: chams are still the separate `GlowProbe` mod.
  Add a model switch (for example `m_HasChams`) that hides the rows and the chams on the figure. The preview keeps
  them on. Don't touch `Mods/GlowProbe`.
- **Spin and look down** tick only through the existing `SetTicked`. Wrap it; don't change the hook code. If you find
  you have to, stop and say so: that changes the review decision.
- **Why "only what changed" matters:** the panic key (End) and the game thread change these values too. Writing the
  whole model back can turn the aimbot on again after a panic.
- Keep: the ini names and save-on-release, the finite and range checks on sliders, `m_EspMutex` around the colours,
  `m_ShowAimbotWindow` following the open page, the aimbot / nudge test exclusion, the window ID, the 250 ms text
  refresh, nothing drawn and no ImGui call while the menu is closed.
- No heap allocation per frame. No `ZHMModSDK.dll` change. No new libraries.
- The look is approved. Don't redesign it.

Also:

- **Preview matches the game.** Give the preview a switch for `m_HasChams`, run `--test` with it on and off, and look
  at a picture of Visuals with it off. No hole where the rows were.
- **Cost (step 7).** `menu-redesign.md` wants `Perf::Step::DrawUi` old menu against new. Say whether the timing can
  still be read in the game since the menu cleanup. If not, the test script compares fps with the menu closed and open,
  on the installed build first and then the new one.
- **Imports.** Confirm the installed `ZHMModSDK.dll` (`2eb67b7a`) exports every function the new `AimAssist.dll`
  imports, the Medium and Bold font getters included. A missing one means the mod doesn't load.

## Cases to handle

- Aim key binding failed: Aimbot box can't be ticked, can always be unticked, problem text shows.
- Spin hooks unavailable or failed: greyed or retryable exactly as today, and both boxes read back after a tick.
- Recoil slider or mode unavailable: same notes and greying as today.
- Menu opened in the main menu or a loading screen: no new game reads from the render thread.
- A hand-edited ini with bad values: same fallbacks as today.
- Mod reload: menu state starts clean.

## Done

- `build-aim.bat` BUILD OK, no new warnings. Lab all green; if a planted bug in `planted.py` pointed at removed
  lines, fix its target and don't drop it. Preview builds and its control test passes.
- If the lab can't drive the in-mod menu, say so. Don't build a large harness for it. The main risk is a control
  wired to the wrong value, so put a table in the report: every control, the value it reads, where it writes, how it
  saves. Check each row against the old code from before your change.
- Report in `docs/reviews/menu-wire-impl.md`: what changed, what is untested, the self-check, install steps with the
  new DLL's SHA-256 and a backup of the installed one, and rollback.
- Self-check: null checks, loop bounds, no pointers kept across frames, no per-frame allocation, files touched, every
  write to game memory (expected: none new).
- In-game test script for the user, under 5 minutes, covering every page. Note that the installed `AimAssist.dll`
  (`40F40BE2`) is older than `main`, so the script also needs a quick check of aimbot, ESP, recoil, spin and look
  down, not only the menu.
- Add your entry to `PROJECT.md`, "Status and next steps".

Commit and push each working change. Plain commit messages in the developer's voice, no AI attribution, signing left on.

## Stop and ask when

The wiring needs a hook, SDK or game-memory change; a control of the old menu has no place in the new one; or anything
would reach online features. Never install.
