# A minimal, rounded menu design

2026-12-29. Branch `ui-alt-work`, **not landed**. Desktop preview only: `tools/menu-preview/minimal/`, built as `out/menu_min.exe`.
The menu in the game, its preview and the first alternative are untouched (`git diff main -- Mods` is empty).

## The idea

One narrow window, one column. Every control is the same shape: a round knob or pill lying in a longer pill. The accent means one
thing, "this is on". Two looks to pick from, soft dark and soft light, with the same layout.

- 26.6 text heights wide and as tall as the open page: 452 x 664 pixels at 1080p for Aimbot, about 452 x 415 for the other two.
- Corners nest: the open page's pill and the round button share their middle with the window's corners.
- No lines, boxes, titles or footer. Space separates the groups.
- Explanations, the colour picker and problems open in a card beside the window. No row moves and nothing covers a control.
- The colour picker is drawn new. ImGui's own is all square corners.

## What differs from the menu in the game

- Keys, fps and build moved behind the round keyboard button. "Aimbot on / ESP on" is no longer shown on the other pages.
- Problems: a mark on the row and the text in a card at the left. The aimbot's shows on every page, as now.
- "15°" and "720°/s" instead of "15 deg" and "720 deg/s".
- The accent is drawn softer than picked. The picked colour itself, and its default red, stay the same.
- "Window opacity" 0.50 is drawn as 0.85. Lower than that, values weren't readable over a bright scene.
- Controls without a hint got one: Skeleton ESP, both ESP colours, thickness, max distance, spin speed, look-down angle, opacity, scale.

Controls, ranges, defaults, labels and greyed states come from the same `Menu::Model`. Chams rows aren't drawn.

## Cost to wire in

Small. No SDK or hook change.

- Copy three `.cpp` and three `.h` files to `Mods/AimAssist/Src`.
- `Ui.cpp`: call `MenuMin::Draw` instead of `Menu::Draw`, and change the type of `m_Ui.m_Menu`.
- One line to set `State::m_Still` from Windows' "Animation effects" setting.
- The look: keep the one that is picked, or add a setting for it.
- The window has its own ID, so a saved position starts over in the middle.
- Dragged out of the game onto another monitor it has square corners: such a window can't be see-through. The current one has that too.
- The test lab runs the current menu's checks. They would have to be swapped for `min_test.cpp`.
- Then a check in the game, which this design has never had.

A frame costs about 120 to 160 us on every page (current menu: 180 to 200 us, measured earlier). It allocates nothing.

## Checks

`menu_min.exe --test`: all pass. Every control by mouse, limits, typing past a limit, greyed controls, the picker, the Tab key,
dragging, animations off. Nothing scrolls or leaves the screen from 1280x720 to 3840x2160 at UI scale 0.75, 1 and 1.5, in every
problem state. 82 pictures in `out/shots`, 41 states in both looks. Built without warnings, and the real window opened once.

## AntiSlopUI audit (commit 3972e17)

No FAIL. The user asked for round shapes everywhere, which overrides the skill's rule against them.

| Item | Result | Evidence |
|---|---|---|
| No purple or indigo | PASS | OVERRIDE: teal -> soft red [brand: the mod's default accent] |
| No gradient text, at most one gradient | PASS | Only inside the colour picker |
| Typeface, weights, sizes | PASS | OVERRIDE: Roboto only, the one text font the SDK loads. Two weights, four sizes |
| Contrast | PASS | Test `contrast`: text at least 4.5:1, also at opacity 0.50 over white and black. Switches and knobs 3:1, with 216 accents. Greyed controls and empty tracks are fainter |
| Dark and light | PASS | Both measured |
| Container widths vary, one full-width break | N-A | One small window, no page sections |
| One dominant element | PASS | The large switch on Aimbot and Visuals. Misc has none, its settings weigh the same |
| Radius scale | PASS | 2.4 window, 1.8 picker, 1.4 cards, 0.8 colour field, the rest pills. OVERRIDE: pills on every control [the user asked for them] |
| No scaling hover, glass or emoji | PASS | Hover only changes shade |
| Copy: no hype, no placeholders | PASS | The current menu's labels |
| Numbers real or labelled | PASS | All from the model |
| Landmarks, `lang`, real buttons, ARIA, `alt`, data fetching | N-A | Web only |
| Overlays close on Escape | PASS | Tests `esp`, `misc` |
| Icon-only controls named | PASS | "Reset colour" by its hint, the keyboard button by its card |
| No secrets | PASS | No network, no keys |
| Focus visible | PASS | `focus-*.png` |
| Controls labelled | PASS | Text on every row |
| Validation states | PASS | Typed values stop at the limits, problems in words |
| Colour never alone | PASS | Switches also move their knob, problems have a mark and text |
| Motion | PASS | Hover 0.15 s, switches 0.20 s, pages and window height 0.25 s. Nothing moves by itself. Static with animations off (test `pages`) |
| Catalogue tells, P0 and HIGH | PASS | None besides the two overrides above (B3 pills, T1 one typeface) |
| Swap the logo unnoticed? | WARN-BRAND-SWAP | There is no logo. Left out on purpose: the window shows only what is needed |
