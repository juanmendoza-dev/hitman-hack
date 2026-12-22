# Agent 1: clean up the menu

## Role

You are the implementer for Hitman Hacks, a single-player, offline-only mod for HITMAN World of Assassination, built as
an internal DLL on ZHMModSDK. The user doesn't write C++ and tests in-game. This file is the whole spec.

Ground rules, never break them:

1. Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
   anything that talks to the game's servers.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. Never install into the game folder. The user asks Agent 0 for that.
4. Never push to the upstream ZHMModSDK remote (`origin` in the SDK clone).

## What the user wants

"We have a lot of things that are not necessary, like the dump log. Remove all of that. Make the UI a lot cleaner."

So: only controls a player uses. No debug readouts, no dump buttons, no paragraphs of text.

## Environment

- Notes repo (reports): `C:\Users\superCookie\Desktop\hitman hacks`, branch `main`.
- Code: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone`. Make branch `ui-cleanup` off `tracers`
  (`5bef2c70`), which is what is installed now. Tracers has no in-game result yet; that doesn't block this. Don't make
  another worktree, disk is tight.
- Build: `build-aim.bat` in that folder, with `RUSTUP_TOOLCHAIN=nightly`.
- Game: 3.300.1.0.
- The window: `Mods/AimAssist/Src/Ui.cpp` and the `Draw*` functions in `AimAssist.cpp` and `Spin.cpp`.

## Layout

Same window, same three tabs. Group controls with `ImGui::SeparatorText`. Explanations become short hover tooltips
(`ImGui::SetItemTooltip`). Grey out (`BeginDisabled`) settings whose parent toggle is off, ESP and tracers included.
Aimbot settings stay usable while the aimbot is off. No animations or custom drawing (performance rules in
`docs/specs/custom-ui.md` still apply).

### Aimbot tab

Aimbot toggle, then one line under it only when something is wrong or missing.

- **Targeting:** FOV, Range, Use head bone, Aim offset up, Head height
- **Movement:** Lock speed, Strength, Lead, Hard lock
- **Switching:** Auto switch target, Retarget delay

Range, Strength and Head height sit under Advanced today: move them up. Head height is still the fallback when a bone
read fails, so never grey it out.

Remove: Advanced header, Look inputs section and both name combos, aim key / game aim / shoot key lines, "Aim at"
combo, "Check actor type read", the whole aimbot status readout, the "time to on target" list, Dump button, help
paragraphs, the healthy "Ready: look names ..." line.

### ESP tab

- **Boxes:** ESP on, Tracers, Max distance, Box colour
- **Skeleton:** Skeleton ESP, colour, thickness, range

Remove: the "alive NPCs / boxes drawn" counts, "Skeleton reads per frame" (stays at its default, 12), the Advanced
header with skeleton stats, UI cost readout and Dump button, the grey note about ranges (tooltip on the range slider).

### Misc tab

- **Spin:** Spin, Spin speed
- **Appearance:** Accent colour and its reset, Window opacity, UI scale, Reset UI settings
- **Keys:** Insert: menu. F11: hide all. End: panic (aimbot off).
- The build date / game version line at the bottom, small and grey.

Spin shows text beside it only when unavailable or not working.

### Frame

- Keep "End = panic" in the left column.
- Status bar: `Aimbot on | ESP on | 144 fps`, plus the not-ready or problem message when there is one. Drop the last
  lock time.

## Keep these

- Every failure and not-ready message: aim key binding failed, "move the mouse sideways, then hold right mouse",
  the spin "unavailable" reasons. Only the healthy chatter goes.
- One readiness message mentions "Advanced, Look inputs". Reword it, that UI is gone.
- `OnDrawUI` still stores `m_UiHasFocus` and `m_ShowAimbotWindow` when the cost timing is removed.
- Ini sections, keys and `UiTab` values, so saved settings still load.
- Shorter labels that repeat ("Colour", "Range") need unique `##ids`; tabs share one child window.

## Code scope

- Delete the draw functions, dump/log functions and helpers that nothing uses once the above is gone. This includes the
  nudge test's window, controls, status and dump (the window is already never called) and the UI cost timing.
- Leave game-thread code alone, even where its data is now unread: aimbot, look-input detour, u_ref sampling,
  `UpdateNudge`, `LookOwner`, bone reads, ESP, tracers, spin.
- Leave the unreachable probe window as it is.
- Automatic warnings and errors in the log stay. Only the on-demand dumps go.
- Only `Mods/AimAssist`. No SDK change, no new dependency, no new hooks. No behaviour or default changes.

## Done

- `BUILD OK`, no new warnings.
- `docs/reviews/ui-cleanup-impl.md` in the notes repo: what was removed and kept, functions deleted, anything you left
  and why, what is untested, and the user's test steps. Test steps must cover: fresh launch, aimbot locks with no
  picker; End stops it; each kept slider still does something; saved settings survive a restart; no ImGui ID-conflict
  popup; all three tabs fit at UI scale 1.0.
- Small commits. Push the code with `git push mine ui-cleanup` and the notes with `git push`. Human commit messages, no
  AI attribution, keep signing on.
- Tell the user in a few lines what changed and what is untested.

## Stop and ask if

A removal would change how a feature behaves, you need an SDK change, or anything would touch online features.
