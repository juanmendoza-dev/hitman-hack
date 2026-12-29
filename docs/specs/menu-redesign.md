# Spec: modern menu with animations, previewed off game

Status: spec approved 2026-12-23, look approved 2026-12-29 (`docs/reviews/menu-design-impl.md`). In the mod since 2026-12-29 without the chams rows (`docs/reviews/menu-wire-impl.md`), not installed yet.

## Intent

The user is happy with what the mod does and wants the menu to look modern and move, without hurting frame rate much.
They want to see and change it on the desktop before it goes into the game.

## Approaches

| | What it is | Trade-off |
|---|---|---|
| **A. Custom ImGui menu (picked by the user)** | Our own drawn widgets and animations, plus a preview app that compiles the same menu code | More work: every control is hand-drawn |
| B. Restyle | Rounding, spacing, colours, a fade | Quick, still looks like the same menu |
| C. Web-style menu (HTML/CSS) | Most design freedom | Needs a browser engine in the game: heavy, crash risk, costs frames |

## Goals

- A modern dark menu: left sidebar with icons, two columns (see The look), on/off switches, custom sliders, a
  segmented Always hit / Wait picker, one accent colour.
- Animations: fade and small content slide on open, gliding tab highlight, content fade on tab change, sliding switch
  knobs, controls brighten on hover. Short (about 0.1 to 0.2 s), driven by frame time.
- A desktop preview the user can click through.

## The look

Settled 2026-12-29, from two inspiration pictures of the user and four layouts built in the preview. Replaces the
one-column direction of 2026-12-23.

- Two columns of rows on dark glass, in groups with a bold title. Every setting of a page shows at once.
- Pages in a capsule of icons at the left: Aimbot, Visuals, Misc. The page's name is the heading.
- A second glass panel at the right with 47's figure between corner brackets.
- Rows are dark strips with rounded corners: name at the left, control in the middle or at the right, number at the right.
- The accent marks what is on or set: switches, slider fills, the open page, the chosen half of a picker. A switch that is
  on has a soft glow. Everything else is a shade of white. Default red.
- Footer: aimbot and ESP on or off, frame rate, what is wrong with the aimbot, the panic key.
- The glass is faked: a see-through gradient, a streak of light and a bright edge. Nothing is blurred.
- Roboto and the Material icons the SDK already loads.

**The figure:** a mannequin in 47's style (bald, dark suit, white shirt, tie, no real face). Our own model, made by
`tools/menu-preview/make_figure.py`, nothing from the game. It turns by itself and by dragging, and shows box, tracer,
skeleton, chams, look down, spin and the aim point as they are set.

## Not goals

- No new features or settings, except a place for chams: on/off, colour seen, colour hidden. No change to what any other
  control does, its range, default or whether it is saved.
- No change to ESP boxes, skeletons, tracers or anything drawn outside the menu window.
- No close animation (the menu draws nothing once closed, and that stays).
- No new font files or libraries. No `ZHMModSDK.dll` change.

Anti-goals: the preview looks different from the game; the menu costs anything while closed; a control gets harder to
use for the sake of looks.

## What stays the same

- Three tabs (ESP is now called Visuals), and every control in them today (`Ui.cpp`, `DrawAimbotControls`, `DrawEspControls`,
  `DrawSkeletonControls`, `Spin::DrawCheckbox`, `Spin::DrawLookDownCheckbox`).
- Tooltips, disabled states, problem messages, the status line, keys (Insert, F11, End).
- Slider clamping and Ctrl+click typing, the accent brightness limit, UI scale, window opacity, saved window position
  (same window ID), the aimbot / nudge test exclusion, save on release.

## How it is built

**Split the menu from the game.** The menu and widget files include only `imgui.h`. They get a plain struct (values,
ranges, disabled flags, problem and status text, fonts) and report what changed. The mod fills the struct from
`AimAssist` and applies the changes. The preview fills it with fake data. Both compile the same files, so what is
previewed is what ships.

**Preview app:** `tools/menu-preview/` in the notes repo, a small Windows program.

- Not inside `Mods/AimAssist/Src`: that CMake file globs everything there into the mod DLL.
- Same ImGui 1.92.8 source (the SDK's vcpkg port, with its desktop backend), the SDK's Roboto and Material icon fonts
  loaded the same way (28 px, icon offset, `FontGlobalScale = height / 1800`), and the SDK's `SetupStyles` values as
  the starting style.
- A game screenshot as background, to judge opacity.
- Switches for the states the game produces: problem message, greyed controls, hooks unavailable.
- Saves a PNG of each tab on request, so the agent can check its own work between rounds.

## Performance rules

These replace the "no animations, stock widgets only" lines in `custom-ui.md`. The rest of that list holds.

- Closed: return before any ImGui call, as today.
- Open: selected tab only, fixed-size animation state, no heap allocation per frame, no blur, no textures.
- Writes to disk only on release.
- Measure the open menu's cost with the existing timing (`Perf::Step::DrawUi`), old menu against new, and report both.

## To check while building

- How often the SDK builds a UI frame (animations are only as smooth as that).
- Whether larger heading text is sharp with the SDK's renderer. If not, use font weight and colour instead.
- Custom widgets must use real ImGui IDs and active state: save on release depends on `IsAnyItemActive()`.

## Workflow

1. Done: the split and the preview.
2. Done 2026-12-29: the look, changed with the user until they approved it.
3. Done 2026-12-29: wired into the mod and built (`docs/reviews/menu-wire-impl.md`). Install needs the user's word, with a backup.
4. Agent 2: skipped while the change stays in menu code. Needed if the SDK, a hook or game memory access changes.

## Done

1. The user approves the look in the preview. Done 2026-12-29.
2. In game: every control does what it did before, settings still save, Insert and F11 behave the same, the menu looks
   like the preview, and no noticeable frame rate change with it closed or open.

## Left to the builder

Nothing about the look. How the mod fills the model and applies the changes.
