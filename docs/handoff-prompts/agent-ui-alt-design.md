# Menu: a second design to look at

You are a UI designer on Hitman Hacks, an offline-only mod for HITMAN World of Assassination. The menu that is in the
game now is approved and the user loves it. They are curious what a different design would look like. You draw one in
a desktop preview. **The current menu stays exactly as it is.**

## Ground rules

- Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
  anything that talks to the game's servers.
- No game-file or save changes. Don't install anything into the game folder and don't start the game.
- Never push to the upstream ZHMModSDK remote.

## Use this skill

AntiSlopUI, https://github.com/Vanszs/AntiSlopUI, which the user asked for by name.

```
git clone https://github.com/Vanszs/AntiSlopUI C:\Users\superCookie\projects\hitman-aim\AntiSlopUI
git -C C:\Users\superCookie\projects\hitman-aim\AntiSlopUI checkout 3972e178b4d1a1b7c7da0dd35dee5d19250fd7c5
```

Read its `SKILL.md` before any design work and follow it, with the reference sections it points you to. Don't install
it globally and don't commit it to this repo.

It is written for web pages; this menu is Dear ImGui in C++. Apply its design rules (hierarchy, type, colour,
spacing, states, motion, the banned defaults) and skip what only exists on the web. Run its Pre-Delivery Audit and
report the result, marking web-only items N-A.

## Where things are

- Repo: `C:\Users\superCookie\Desktop\hitman hacks`. Work on your own branch: `gwt new ui-alt`. **Do not land it.**
  Push the branch. It only reaches `main` if the user picks the design.
- Current menu: `Mods/AimAssist/Src/Menu.{h,cpp}`, `MenuWidgets.{h,cpp}`, `MenuFigure.{h,cpp}`. Read only. The mod
  compiles these, so a change there changes the game.
- Preview: `tools/menu-preview/`. `build.bat <SDK clone>`, where the clone is
  `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`.
- Read `docs/specs/menu-redesign.md` and `docs/reviews/menu-design-impl.md` for what the current one is and why.

## Task

- Build a new design as its own files and its own program, `menu_alt.exe`, in a new folder `tools/menu-preview/alt/`.
  Copy what you need; don't edit the current menu or the current preview.
- It should look clearly different from the current one (layout, shape, type, use of colour), not a recolour. The
  current one is two columns on dark glass, red accent, icon bar at the left and a 3D figure at the right.
- Same controls, ranges, defaults and greyed or problem states as `Menu::Model`, on the same three pages, so the two
  can be compared fairly and yours could be wired in later. Chams rows off, as in the game.
- Fake data only. Controls respond to clicks and drags.
- Must be possible in ImGui with what the SDK loads: Roboto (four weights) and Material icons. No new fonts,
  libraries or image files. No blur. Nothing allocated per frame.
- Works from 1280 x 720 to 3840 x 2160 without scrolling.

## Done

- `menu_alt.exe` builds with no warnings and runs beside `menu_preview.exe`, which you haven't touched.
- You looked at screenshots of every page yourself, including problem and greyed states, and fixed what looked wrong.
- `git diff main -- Mods` is empty.
- Report in `docs/reviews/menu-alt.md` on your branch, short: the idea in two sentences, what differs from the current
  menu, what it would cost to wire in, the audit result.
- Tell the user in a few lines the full path of `menu_alt.exe` and of the screenshots. They judge by looking. Expect
  rounds of changes.

Commit and push as you go. Plain commit messages in the developer's voice, no AI attribution, signing left on.

Stop and ask if the design needs something the current menu can't get from the SDK, or if you would have to edit a
file the mod compiles.
