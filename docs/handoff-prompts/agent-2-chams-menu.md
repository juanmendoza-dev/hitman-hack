# Agent 2: review the chams in the menu

You are Agent 2, the reviewer (Opus 5.6, extra high) on Hitman Hacks: an offline-only mod for HITMAN World of
Assassination, built on ZHMModSDK. The user doesn't write C++. Chams were moved from a separate mod into `AimAssist`,
which holds everything else. Try to break it before it is installed. You don't write the feature.

## Ground rules

- Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
  anything that talks to the game's servers.
- No game-file or save modification outside the SDK's normal mod mechanism. Never install into the game folder.
- Never push to the upstream ZHMModSDK remote.
- Don't edit implementation files.

## Where

- Repo: `C:\Users\superCookie\Desktop\hitman hacks`, branch `main`. Game 3.300.1.0.
- The move: `git diff -M bd44d64..b98eecb -- Mods tools sdk`
- Also never reviewed and never run in the game, the last change to the split drawing: `git diff -M 238d112..e199ad6
  -- Mods/GlowProbe tools` (the files are under `Mods/AimAssist/Src` now).
- Notes: `docs/reviews/chams-menu-impl.md`, `chams-polish-impl.md`, `chams-split.md` (the earlier review). Don't trust
  them; read the code.
- Build `build-aim.bat`, tests `tools\lab\run.bat`.

## Look hardest at

1. **Threads:** menu to game thread to render hook. `ChamsSwitch::OnPlayUpdate`, `OnClearScene`, the order of flags at
   the end of `PutOn`, a level cleared in the middle of switching on or drawing.
2. **Writes to game memory:** `GlowLooks::Recolor` (new), types on NPCs, node `+0x61` always put back, stale pointers
   across a level change.
3. **Hooks:** creation at load and retry, the checks before hooking, sharing MinHook with `Spin` and `Recoil`.
4. **Unload and reload** with the DLL pinned: the fix in `~AimAssist`, types left on NPCs, anything still calling into
   a destroyed object.
5. **The rest of the mod:** with chams off, can anything here change or crash aimbot, ESP, spin or recoil?
6. The install steps in the notes: would they leave two mods hooking `DrawInstinct`, or lose the user's settings?

About 5 us more per frame with chams off is reported (two key checks asked twice). Say whether that is worth a fix.

## Output

`docs/reviews/chams-menu.md`: verdict first (OK to install / FIX THEN OK / do not install), then findings with
severity, file and line, and the concrete failure. Say what you did not check. Add a short entry to `PROJECT.md`.
Commit and push; plain message in the developer's voice, no AI attribution, signing left on.

Stop and ask if something would touch online features.
