# Agent 1: move chams into the menu

You are Agent 1, the implementer (Opus 5.6, extra high) on Hitman Hacks: an offline-only mod for HITMAN World of
Assassination, built on ZHMModSDK. The user doesn't write C++. Chams work today as a separate mod, `GlowProbe`. You
move them into `AimAssist`, so they are switched and coloured in its menu. You build; you don't install.

## Ground rules

- Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
  anything that talks to the game's servers.
- No game-file or save modification outside the SDK's normal mod mechanism.
- Never install into the game folder.
- Never push to the upstream ZHMModSDK remote. Never commit mod source in the SDK clone.

## Where things are

- Repo: `C:\Users\superCookie\Desktop\hitman hacks`, branch `main`. Read `PROJECT.md`, "Where the code lives". Work
  there with `gwt new chams-menu`, and land when green. The worktree `hitman hacks-ui-alt` is not yours.
- Build: `build-aim.bat`. Tests: `tools\lab\run.bat`, `tools\menu-preview\build.bat`, `menu_preview.exe --test`.
- Game 3.300.1.0.

## Read first

- `docs/reviews/chams-polish-impl.md`, `chams-split-impl.md`, `chams-split.md`: how chams work and every write to
  the game.
- `docs/reviews/menu-wire-impl.md`, and `menu-design-impl.md` step 6 under "Wiring it in".
- `docs/reviews/hook-fix-impl.md`: hooks created late failed with "MinHook failed".
- `Mods/GlowProbe/Src/*`, `Mods/AimAssist/Src/{Ui,Menu,Spin,AimAssist}.*`.

## Verified and not

- The user has seen the split (green seen, red covered, through walls) work, with `GlowProbe` build `c253da32`.
- `main` holds a newer version (`b99cd929`): 62 NPCs, review fixes L1 to L5, old tests removed. **It has never run in
  the game.** You are moving that one.
- The edge static is very likely the game's upscaling. Not part of this task.
- Not known: whether the glow uses a colour's opacity. Find out from the exe; if it doesn't, or you can't tell, the
  two pickers have no opacity control rather than one that does nothing.

## Task

- Chams live in `AimAssist`. Turn on `Menu::Model::m_HasChams`: switch, colour seen, colour hidden. The figure in the
  menu follows them. F2 and Num + keep working and stay in step with the switch.
- Off at every start. The two colours are saved with new ini names, save on release like the others, with checks for
  bad values. Defaults: today's green and red.
- A colour changed while chams are on shows at once, without writing to the game every frame of a drag if nothing
  changed.
- The `GlowProbe` mod goes away (`git mv` what you keep). Move its tests (`tools/glow`, the lab suite) with it and
  don't drop any.
- Create the `DrawInstinct` hook the way `Spin` does since the hook fix, and keep every check `GlowProbe` makes before
  hooking (build, first bytes, one caller, refuse a foreign hook).
- Look at unload and reload: `AimAssist` is pinned once `Spin` has hooks. Say what happens to the chams hook, the
  types and the colours in each case.

Why care: this hooks the render thread and writes game memory inside the mod that holds everything else. A fault here
takes the aimbot and ESP down with it.

## Cases to handle

Chams on through a mission restart, main menu, loading screen, pause, save load, cutscene, NPC death, holding
Instinct. Wrong game build: the rows are greyed with the reason and nothing is hooked. Hook fails: same, and it can be
retried. Menu closed: chams keep working. F11: decide nothing new, say what it does today and keep it.

## Constraints

- No `ZHMModSDK.dll` change, no new libraries, no heap allocation per frame, no pointers kept across frames.
- With chams off, the cost and the other features are unchanged.
- Don't redesign the menu. Don't change how the split draws.

## Done

- Build OK with no new warnings, lab green, preview builds and its control test passes, `mod-menu` covers the three
  new controls.
- Report in `docs/reviews/chams-menu-impl.md`: what changed, every write to the game, what is untested, self-check
  (null checks, loop bounds, no pointers across frames, no per-frame allocation, files touched, threads).
- Install steps in the report: back up `AimAssist.dll`, `aimassist.ini` and `mods.ini`; take `GlowProbe.dll` out of
  `Retail\mods` (move it to `mods-disabled`) and `[glowprobe]` out of `mods.ini`, because two mods must never hook the
  same function; SHA-256 of the new DLL; imports checked against the installed `ZHMModSDK.dll`; rollback.
- An in-game test script under 5 minutes.
- Add your entry to `PROJECT.md`. Say that Agent 2 reviews before install.

Commit and push each working change. Plain commit messages in the developer's voice, no AI attribution, signing left on.

## Stop and ask when

It needs an SDK change, a new hook or a new kind of write beyond what `GlowProbe` does today, or anything would reach
online features. Never install.
