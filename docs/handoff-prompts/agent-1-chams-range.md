# Agent 1: Chams range

You are Agent 1, the implementer (Opus 5.6, extra high) on Hitman Hacks, an offline-only mod for HITMAN World of
Assassination built on ZHMModSDK. The user doesn't write C++. Build what `docs/specs/chams-range.md` describes.

## Ground rules

- Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
  anything that talks to the game's servers.
- No game-file or save modification outside the SDK's normal mod mechanism. Never install into the game folder.
- Never push to the upstream ZHMModSDK remote. Never commit mod source in the SDK clone.

## Setup

- Repo `C:\Users\superCookie\Desktop\hitman hacks`, branch `main`; use `gwt new chams-range` and land when green.
  Read `PROJECT.md`, "Where the code lives". Game 3.300.1.0.
- Build `build-aim.bat`. Tests `tools\lab\run.bat`, `tools\menu-preview\build.bat`, `menu_preview.exe --test`.

## Notes

- Installed and working in the game: chams in the menu and Active track (`AimAssist.dll` 5ce2e257).
- The range is `Chams::c_Range`. `ChamsSwitch.cpp` has a `static_assert` that the glow fades no nearer than it.
  Follow how `skeleton_range` gets from the menu to the ini and the game thread.
- Expected: no new hook, no new game call, no new kind of write to game memory. Stop and ask if it needs one.
- Report must include: files touched, how often the slider makes the mod call into the game, test results, a test
  script under 5 minutes, install and rollback steps with the DLL's SHA-256.
- Add an entry to `PROJECT.md`. No Agent 2 review unless the point above changes.
- Commit and push each working change; plain messages in the developer's voice, no AI attribution, signing left on.
