# Menu design: two columns and a turning figure

2026-12-29. Spec: `docs/specs/menu-redesign.md`. The look is approved. **It is only in the desktop preview: the game still shows the old menu.** Nothing installed, game never started.

## What was agreed

| | |
|---|---|
| Layout | two columns of settings, pages in an icon bar at the left, 47's panel at the right |
| Style | dark glass, rows with rounded corners, switches with a soft glow, red for what is on or set |
| Pages | Aimbot, Visuals (was ESP), Misc |
| Figure | a 3D mannequin in 47's style that turns by itself, or by dragging. Our own model |
| Live | box, tracer, skeleton, chams, look down, spin and the aim point show on the figure, in the chosen colours |
| Size | 68 x 31 font sizes, 1156 x 527 at 1080p. Fixed, as large as the UI scale says, never larger than the screen |

Four layouts were built. The other three (gears, pills, figure in the middle) are out of the code, last seen in `ef57aab`.

**Pictures:** `tools/menu-preview/out/look` in the main folder, the four drafts in `out/drafts`. Not in git. New ones: `menu_preview.exe --shots <folder> look`.

**Try it:** `tools\menu-preview\out\menu_preview.exe`. The "PREVIEW" window switches the game's error messages on and off.

## What works and what doesn't

| | |
|---|---|
| Every control of the old menu | has a place, same range and default. A few labels are shorter, like "ESP" for "ESP on" |
| **Chams controls** | only change the figure. Chams are still the separate mod `GlowProbe`, on F2 or Num +, with fixed colours |
| Glass | faked: a see-through dark gradient, a streak of light, a bright edge. The game behind it isn't blurred |
| The figure | isn't the game's 47 and doesn't wear his current disguise |
| Chams on the figure | the split at the waist-high wall is only an example of seen and hidden |
| Distances | max distance and skeleton range don't show on the figure |
| Readable text | looked at over a white scene at opacity 0.86. By calculation, over pure white at the lowest opacity, 0.50, titles get weak (about 3:1) and the grey footer text hard to read (about 2.4:1). Rows keep 4:1 or more. At the default 0.95 everything is above 7:1 |

**Different from the old window:** no title bar, it is dragged by any empty part, but not by the figure, which turns. It can't be resized by its edges, only with UI scale.

## Cost

- **Open:** about 0.27 ms per frame on this PC, processor only, measured in the preview.
- **Closed:** nothing, `Draw` isn't called.
- **Allocations per frame:** none on any page, counted by the test.
- **Graphics card:** not measured. No textures, all plain triangles.
- The figure has 2,836 points and 4,998 triangles.

## Wiring it in, a later task

**SDK change: none.** The four fonts come from `SDK()->GetImGuiRegularFont()`, `Medium`, `Bold` and `Black`. The menu files are already compiled into `AimAssist.dll`, but nothing calls them.

1. **`Ui.cpp`, `DrawWindow`:** fill a `Menu::Model` from the current values, call `Menu::Draw`, apply only what `Model::Changed` reports. Keep one `Menu::State` in `AimAssist`.
2. **`Spin`:** its boxes draw themselves today (`DrawCheckbox`, `DrawLookDownCheckbox`). `Spin.h` needs new functions instead, around code that is already in `Spin.cpp`:
   - **Tick:** through the existing `SetTicked`, never by setting the value. It turns the game hooks on with the first box and off with the last, under `g_HookMutex`, and tries again after a failed hook.
   - **State:** read both boxes again after a tick. When the hooks can't be turned on, `SetTicked` unticks both.
   - **Can it be ticked:** `CanTick`.
   - **Text:** `DrawBox` puts it together from the status and the reason. The new one writes it into a fixed buffer that lives until `Menu::Draw` returns.
   - `Recoil` has its texts already (`SliderProblem`, `ModeProblem`).
3. **Keep as it is:**
   - `m_ShowAimbotWindow` is set from the open page
   - ticking Aimbot unticks the nudge test
   - box and skeleton colours are read and written under `m_EspMutex`
   - settings keep their names in the ini, and are saved once nothing is held
   - the window's ID is the old one, so its saved position still counts
4. **Reset buttons:** `ResetAccent` and `ResetUi` only report a press. The mod puts the defaults back.
5. **Remove** the old tabs, the old accent code in `UiState` and `DrawAimbotControls`, `DrawEspControls`, `DrawSkeletonControls`.
6. **Chams:** the rows must not reach the game before they do something. Either move chams into AimAssist first, or leave the rows out until then. The two colours go to `GlowLooks::Paint`. They need new ini names. Whether the glow uses the picker's opacity isn't known.
7. **Measure** `Perf::Step::DrawUi`, old menu against new.

**Agent 2:** not needed for 1 to 5 as long as step 2 only wraps `SetTicked` and doesn't change the hook code itself. Needed if it does, and for chams, which has hooks.

**The real 47 in the panel:** possible, not proven. The SDK's Editor mod draws a game object live into a picture (`AssetPreview`). It needs render hooks and a second camera, works only in a loaded level, and can't show in the preview.
A separate job, with its own probe and an Agent 2 review. Not started.

## Tests

- **Lab:** `tools\lab\run.bat`, 52 of 52 passed at `0218d35`, together with the new chams from `main`. That includes building `AimAssist.dll` with the new files, and the speed comparison: within 2.5 microseconds per frame of the lab's baseline `311ac38b`. The mod doesn't draw this menu yet, so that isn't its cost.
- **`build.bat`:** BUILD OK, no warnings.
- **Control test** (`menu_preview.exe --test`): 151,537 checks, 0 failed. Real clicks, drags, typing and keys on every control, that nothing else changes, tooltips on greyed controls, and that no page needs scrolling at five screen sizes from 1280 x 720 to 3840 x 2160, with every error message showing.
- **Planted mistake** `menu-wrong-value` (the range slider changes the FOV): caught.
- **Pictures looked at:** every page on, off and with errors, tooltip, typing, colour picker, keyboard focus, white, black and blue accent.

## Untested

- Everything in the game: how it looks over it, the frame rate, the mouse, a second monitor.
- How chams, spin and look down on the figure compare with the real ones.

## Self-check

| | |
|---|---|
| Game memory, hooks, threads | none. The menu files include only `imgui.h` and run on the render thread |
| Null checks | the texts are never null by contract. The chams, box and skeleton colours point into the model for one call |
| Loop bounds | fixed sizes, all from the generated table |
| Indices | 16 bit. The figure adds a few thousand points to a list that may hold 65,535 |
| Allocations | none per frame, counted |
| Writes to the game, saves or online features | none |
| Game files | none used. `make_figure.py` makes the figure from formulas |
| Files | `Mods/AimAssist/Src/{Menu,MenuWidgets,MenuFigure}.*`, `MenuFigureMesh.h` (made by `make_figure.py`, don't edit it by hand), `tools/menu-preview/*`, `docs/specs/menu-redesign.md`, this file |
| Outside the menu files | `tools/lab/build.py`: also builds `MenuFigure.cpp`. `tools/lab/planted.py`: the planted mistake finds the changed line again |

## PROJECT.md entry

95. 2026-12-29: menu look approved by the user (notes `docs/reviews/menu-design-impl.md`, spec `docs/specs/menu-redesign.md`). Two columns on dark glass, icon bar, and a turning 3D mannequin in 47's style (our own model, nothing from the game) that shows box, tracer, skeleton, chams, look down and spin. Chosen from four layouts. Preview only: the game still shows the old menu, nothing installed. The chams controls do nothing yet, chams are still their own mod. No SDK change needed. Next: wire it into the mod, with chams moved in first or their rows left out.
