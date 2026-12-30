# A second menu design

2026-12-29. Branch `ui-alt-work`, **not landed**. Desktop preview only: `tools/menu-preview/alt/`, built as `out/menu_alt.exe`.
The menu in the game and its preview are untouched (`git diff main -- Mods` is empty).

## The idea

A wide, low strip at the bottom of the screen, so the middle stays free to see the game. Every control is a flat bar that fills up with what is set, and a drawing across the top shows what the settings do on a scale of 0 to 200 m.

## What differs

| | In the game now | This one |
|---|---|---|
| Shape | Two panels, 68 x 31 text heights, centre of the screen | One strip, 76 x 27, bottom centre |
| Pages | Icon bar at the left | Three names in the header, with on/off |
| Surfaces | Dark glass | Black header, dark drawing, light sheet with the settings |
| Accent | Every switch, slider and choice, and the open page | Only a main switch that is on, and what it does in the drawing |
| Main switch | A row like the others | A large tile |
| Sliders | Track and knob, value beside it | The whole row is the slider |
| Drawing | Turning 3D figure | 47 and an example crowd: range, FOV, aim height, boxes, skeleton, tracers, spin, look down |
| Help | Tooltips | One fixed line at the bottom |
| Problems | Lines between the rows | Amber field in the header, amber box under the column. No row moves |

Controls, ranges, defaults, labels and greyed states come from the same `Menu::Model`. Chams rows aren't drawn.

One setting looks different: at "Window opacity" 0.50 the surfaces are drawn at 0.75. At a real 0.50 the small text wasn't readable over a bright scene.

## Cost to wire in

Small. No SDK, hook or settings change.

- Copy three `.cpp` and four `.h` files to `Mods/AimAssist/Src` (the build picks them up).
- `Ui.cpp`: call `MenuAlt::Draw` instead of `Menu::Draw`, and change the type of `m_Ui.m_Menu`.
- One new line: set `State::m_Still` from Windows' "Animation effects" setting. Without it the menu always animates.
- The window has its own ID, so a saved position starts over at the bottom centre.
- Chams rows would have to be added if chams come back.
- The test lab runs the current menu's checks. They would have to be swapped for `alt_test.cpp`.
- Then a check in the game, which this design has never had.
- At UI scale 1.5 it fills the width of a 16:9 screen. On 16:10 it stops growing before that, so it still fits.

A frame costs about the same: 213, 206 and 40 us for the three pages, against 197, 182 and 195 us now (one run each, one after the other). It allocates nothing.

## Tests

`menu_alt.exe --test`: all pass. Every control by mouse, limits, typing past a limit, greyed controls, Tab to the last control, Escape in the colour picker, dragging, animations off. No page scrolls or leaves the screen at 1280x720, 1920x1080, 1920x1200, 2560x1080, 2560x1440 and 3840x2160, at UI scale 0.75, 1 and 1.5, in every problem state. 49 pictures in `out/shots`, all looked at, and the real window opened beside `menu_preview.exe`.

`menu_preview.exe` has a small bug, left alone here: closed with Alt+F4 it saves its windows' positions as 0,0, so the next start has them in the corner. "Quit preview" is fine. `alt_preview.cpp` has the fix, one `break` after the message loop.

## AntiSlopUI audit (commit 3972e17)

No FAIL. One exception, under Motion.

| Item | Result | Evidence |
|---|---|---|
| No purple or indigo | PASS | `Shade` in `MenuAltWidgets.h`. OVERRIDE: red accent, the mod's existing default and the user's to change |
| No gradients | PASS | Only inside ImGui's colour picker |
| Typeface, weights, sizes | PASS | OVERRIDE: Roboto only, the one text font the SDK loads. Two weights, sizes 1 / 1.25 / 1.95 |
| Contrast | PASS | Test `contrast`: at least 4.8:1 at opacity 0.50 and 0.95 over white and black. Test `accent`: at least 4.5:1 on 216 accents. Greyed controls not measured |
| Light or dark | PASS | Light settings, dark drawing, so the ESP colours show as they do over a game scene |
| Widths vary, one full-width break | PASS | Columns differ per page, the drawing runs to the window's edge |
| One dominant element, no repeated grid | PASS | The main switch. Four, four and three columns |
| Radius scale | PASS | 0.35 window, 0.3 popup, 0.18 controls |
| No scaling hover, glass or emoji | PASS | Hover only changes shade |
| Copy: no hype, no placeholders | PASS | Labels are the current menu's |
| Numbers real or labelled | PASS | All from the model |
| Sample content labelled | PASS | "Example crowd" |
| Landmarks, `lang`, real buttons, ARIA, `alt`, data fetching | N-A | Web only |
| Overlays close on Escape | PASS | Tests `esp`, `misc` |
| Icon-only controls named | N-A | There are none |
| No secrets | PASS | No network, no keys |
| Focus visible | PASS | `input-focus-*.png` |
| Controls labelled | PASS | Text in every bar |
| Validation states | PASS | Typed values stop at the limits, problems in words |
| Colour never alone | PASS | On/Off in words, fill length, values |
| Motion | PASS | Hover 0.10 s, switches 0.15 s, fades 0.18 s, drawing height 0.20 s. Static with animations off (test `still`). OVERRIDE: 47 turning on Misc doesn't pause on hover, because it shows the speed being set |
| Catalogue tells, P0 and HIGH | PASS | Went through every P0 and HIGH row: no P0, one HIGH (the turning figure above). Three would block |
| Swap the logo unnoticed? | PASS | The drawing only fits this mod |
