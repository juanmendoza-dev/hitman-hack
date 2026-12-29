# UI design session: a modern menu, iterated with the user in the preview

## Role

You design the menu of Hitman Hacks, a single-player, offline-only mod for HITMAN World of Assassination, built on
ZHMModSDK with Dear ImGui. The user doesn't write C++. They find the current menu bad and want a much more modern one.
Brainstorm with them, then iterate in the desktop preview until they like it. They decide the look; you build it.

Ground rules, never break them:

1. Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
   anything that talks to the game's servers.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. Never install into the game folder, never launch the game.
4. Never push to the upstream ZHMModSDK remote.

## Where things are

- Repo `C:\Users\superCookie\Desktop\hitman hacks`, pushed to `origin`. `PROJECT.md`, "Where the code lives".
- Menu code: `Mods/AimAssist/Src/Menu.*` and `MenuWidgets.*`. They include only `imgui.h`, so the preview draws exactly
  what the game would. Not wired into the game yet; the old menu still draws there.
- Preview: `tools\menu-preview\build.bat C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`, then
  `out\menu_preview.exe` (`--shots <folder>` saves pictures, `--test` checks the controls).
- Earlier spec: `docs/specs/menu-redesign.md`. **Its "Direction" section is dropped** (one plain column, no cards, no
  glow): the user doesn't like the result. Its "What stays the same" and the performance rules still hold, except where
  this file says otherwise. Update that spec with what you and the user settle.

**Another agent is working on chams at the same time.** Work in your own worktree (`gwt new ui`), touch only the menu
files, `tools/menu-preview` and docs. **Don't run `build-aim.bat`**: the clone's build is shared and would be pointed
at your worktree in the middle of their work. The preview doesn't need it. Don't edit `PROJECT.md`; put your entry at
the end of your report.

## The inspiration

Look at both before anything else, in `C:\Users\superCookie\projects\hitman-aim\ui-inspo\`. The user wants a
combination of them, and said they have more: ask for it.

1. `1-modern-style.png`, **the style**: a dark, see-through window over the scene, a slim icon sidebar, tabs as pills
   along the top with a search box, settings in two columns of rounded rows with switches and sliders.
2. `2-toggles-and-character.png`, **the layout**: two titled columns (Aimbot, Visuals) with red switches, a gear on
   rows that have their own settings, thin red sliders, icons at the bottom of the sidebar, and a separate panel on the
   right showing a character framed by corner brackets. They want this "buttons plus character on the side", with Agent
   47 as the character.

Take the look and layout, not their features. Silent aim, team check, weapon names and the like are not ours. Don't
draw a search box, a gear or a save icon unless it does something.

## The character panel

- The panel should be a live preview: turning on boxes, skeleton, tracers or chams changes the figure, in the colours
  chosen. That is what makes it more than decoration.
- **Don't draw Agent 47 yourself, and don't pull the model or art out of the game files.** 47 is IO Interactive's
  character. Offer the user two options: a screenshot of 47 that they take in their own game, kept on their PC and
  never committed (the repo is public), or an original figure. Tell them this at the start.
- A picture needs a texture in the game, which the old performance rules excluded and the SDK may or may not make easy.
  The preview can load one. Say clearly whether it can work in the game before the user counts on it.

## Controls

Every control in today's `Menu.h` has to have a place, working as before. Add a Visuals place for chams: on/off, colour
seen, colour hidden. It does nothing yet (chams are still a separate mod), so say so in your report. No other new
features.

## How to work

- Ask one question at a time, with a sensible default. Offer 2 or 3 layout directions as preview pictures early, then
  refine the chosen one. Short rounds: build, show pictures, ask.
- Keep the menu cheap: nothing drawn when closed, no heap allocation per frame, no real blur (fake the glass with
  opacity and gradients, and say it is faked).
- Text must stay readable over a bright scene.
- When the user approves the look: stop. Wiring it into the game is a later task, after chams land.

## Done and report

The user has approved preview pictures. `build.bat` says BUILD OK and `menu_preview.exe --test` passes.
`docs/reviews/menu-design-impl.md`: what was agreed, pictures' folder, what will and won't work in the game, what
wiring it in needs (including any SDK change), and your `PROJECT.md` entry. Small commits, plain messages, **no AI
attribution, session links or trailers of any kind**, signing on, pushed, clean tree. Land with `gwt land ui` only
when the preview test passes.
