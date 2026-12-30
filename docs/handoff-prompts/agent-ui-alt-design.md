# Menu: a super minimalist, rounded design to look at

You are a UI designer on Hitman Hacks, an offline-only mod for HITMAN World of Assassination. You draw a new menu
design in a desktop preview for the user to look at. The menu in the game is approved and loved; **it stays exactly as
it is.**

## Ground rules

- Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
  anything that talks to the game's servers.
- No game-file or save changes. Don't install anything into the game folder and don't start the game.
- Never push to the upstream ZHMModSDK remote.

## What the user wants

"Something more modern. A super minimalist design that would be beautiful and easy on the eyes, a lot of rounded shapes
if possible."

They saw a first alternative (`menu_alt.exe`: a wide strip at the bottom, black header, a range drawing, a light sheet,
filled bars) and it wasn't it. Too much was going on. Don't restyle it; start over.

What that means here:

- **Rounded everywhere:** large window corners, pill switches, pill sliders with round knobs, pill tabs, round buttons.
  No sharp corner anywhere. Corners nest: an inner radius is smaller than the one around it.
- **Minimal:** one small, calm window. Lots of space. No borders, dividers, boxes inside boxes, drawings or footer
  clutter. Show only what is needed; explanations go in tooltips.
- **Easy on the eyes:** soft, low-glare colours (no pure black or white), one gentle accent, readable text, slow and
  quiet motion.

Show two versions in the first round, one soft dark and one soft light, so the user can pick.

## Use this skill

AntiSlopUI, cloned at `C:\Users\superCookie\projects\hitman-aim\AntiSlopUI` (commit
`3972e178b4d1a1b7c7da0dd35dee5d19250fd7c5`; if it's missing, clone https://github.com/Vanszs/AntiSlopUI there and
check that commit out). Read `SKILL.md` before any design work and follow it. Don't install it globally or commit it.

It is written for web pages; this menu is Dear ImGui in C++. Apply its design rules, skip what only exists on the web,
run its Pre-Delivery Audit and mark web-only items N-A. Where one of its rules fights what the user asked for above
(for example how round things may be), the user wins; note it as an override.

## Where things are

- Work in the existing worktree `C:\Users\superCookie\Desktop\hitman hacks-ui-alt`, branch `ui-alt-work`. **Do not
  land it.** Push the branch.
- `tools/menu-preview/alt/` is the first alternative. Leave it. Its build script, preview shell and test are good
  starting points to copy from.
- Current menu: `Mods/AimAssist/Src/Menu*.{h,cpp}`. Read only: the mod compiles these.
- Build: `build.bat <SDK clone>`, clone at `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`.

## Task

- New folder `tools/menu-preview/minimal/`, new program `menu_min.exe`.
- Same controls, ranges, defaults and greyed or problem states as `Menu::Model`, on the same three pages, so it could
  be wired in later. Chams rows off. No 3D figure and no drawing.
- Fake data only. Controls respond to clicks and drags.
- ImGui with what the SDK loads: Roboto (four weights) and Material icons. No new fonts, libraries or image files. No
  blur. Nothing allocated per frame.
- Smooth edges on every curve, at any size. Works from 1280 x 720 to 3840 x 2160 without scrolling.

## Done

- `menu_min.exe` builds with no warnings. `git diff main -- Mods` is empty.
- You looked at screenshots of every page in both versions, including problem and greyed states, and fixed what looked
  wrong: clipped text, jagged corners, uneven spacing.
- A few checks that every control still works. Don't spend long on tests before the user has picked a look.
- Short report in `docs/reviews/menu-minimal.md`: the idea, what it would cost to wire in, the audit result.
- **Send the screenshots into the chat** (SendUserFile) if you have that tool, since the user is often on their iPhone.
  Also give the full path of `menu_min.exe`. Then wait: they judge by looking. Expect rounds of changes.

Commit and push as you go. Plain commit messages in the developer's voice, no AI attribution, signing left on.

Stop and ask if the design needs something the SDK doesn't give, or if you would have to edit a file the mod compiles.
