# Custom UI: one window, tabs, no SDK menus (design draft)

Status: approved by the user 2026-12-21 (SDK-patch route, Insert shows only our window). Prompt: `docs/handoff-prompts/agent-1-custom-ui.md`. Not built. Build **after** the skeleton ESP and aimbot reactivity branches are
merged (both add controls to the old panels; the new UI moves them).

## What the user wants

- Press Insert: see **only our window**. No SDK menu bar, no mod list, no other mods' menus, no console.
- Plain and organized. Tabs: **Aimbot**, **ESP**, **Misc** (called Settings). Misc has the UI colour.
- No fancy 3D or animation. Readable, same behaviour as now.

## Facts from the SDK source (`ZHMModSDK/Src/ModSDK.cpp`, `UI/`)

- `ModSDK::OnDrawUI(hasFocus)` draws `m_UIConsole`, `m_UIMainMenu` (the top bar, which calls every mod's
  `OnDrawMenu`), `m_UIModSelector`, then every mod's `OnDrawUI`. Insert toggles the SDK's UI focus (`console_key` in
  `mods.ini` = 0x52 here).
- So hiding the SDK menus means **skipping those three `Draw` calls** while our window is the active one. That is an SDK
  change (a small patch in our fork, built into `ZHMModSDK.dll`), not something a mod can do alone. Installing that
  DLL is an install into the game folder: only on the user's say-so, with a backup of the current one.
- Mods can already add their own window from `OnDrawUI` (AimAssist does today). ImGui is available, the SDK has regular
  and black fonts.

## Layout

One window, centred, about 720 x 480, movable, remembers position, dark theme with one accent colour.

```
+---------------------------------------------------------------+
| HITMAN HACKS                                   fps 143   [x]  |
+-----------+---------------------------------------------------+
| Aimbot    |  (content of the selected tab)                    |
| ESP       |                                                   |
| Misc      |                                                   |
|           |                                                   |
| End = stop|                                                   |
+-----------+---------------------------------------------------+
| status line: aimbot state, last lock time, bone/fallback      |
+---------------------------------------------------------------+
```

- **Aimbot tab:** master toggle; Lock speed, FOV cone, Use head bone, Aim offset, Hard lock, Lead, Auto switch +
  retarget delay; the current status and the "time to on-target" list; Dump to log button. Basic settings on top,
  an "Advanced" collapsing header for the rest.
- **ESP tab:** box ESP toggle, colour, range; skeleton ESP toggle, colour, thickness, range, reads per frame; the cost
  readout under "Advanced".
- **Misc tab:** UI accent colour (colour picker), window opacity, UI scale, hide-key reminder (Insert, F11), reset UI
  settings, version / game build line. No BoneProbe launcher.
- Left column bottom: the panic key reminder (End).
- A small always-on status line is optional; the aimbot already shows its state in the window.

## How it is built

- New files in `Mods/AimAssist`: `Ui.h/.cpp` with `DrawWindow()` and one function per tab. The existing panel code moves
  into `DrawAimbotTab()` / `DrawEspTab()` as is (no logic changes); the state and settings structs stay where they are.
- Accent colour is stored with the other settings (the file the mod already saves, if any) and applied by pushing
  ImGui style colours at the start of our window only (so other windows are unaffected).
- SDK patch (fork): a `bool` the mod sets through the SDK interface (or a `hide_sdk_menus` entry in `mods.ini`) that
  makes `OnDrawUI` skip the console, main menu and mod selector. Default off: unchanged SDK behaviour when unset.
  Insert still toggles focus as now. The crash-reporting prompt stays as is.
- Our window shows only while the SDK has UI focus (same as today), so the game is unobstructed otherwise.

## Risks / open points

- Hiding the mod list also removes the SDK's own way to reach other mods' windows. The user only runs our mods; the
  `mods.ini` switch lets them turn the SDK menus back on.
- Changing `ZHMModSDK.dll` is the first time we ship a modified SDK DLL. Needs Agent 2 (it changes UI focus / input
  handling) and a backup-then-install step.
- Focus handling: the aimbot stops when the panel has focus (existing behaviour, keep).
- Colour setting must not make text unreadable: clamp lightness, provide a reset.

## Decisions (user, 2026-12-17)

1. Tabs: Aimbot / ESP / Misc.
2. BoneProbe window: dropped, no launcher in Misc.
3. Colour: one accent colour (default red), dark theme only.

## Performance rules (user, 2026-12-17)

Plain ImGui, tuned for frame cost over looks.

- No animations, fades, gradients, shadows, rounded-corner effects or custom draw-list art. Stock widgets only.
- Draw the window only while the SDK has UI focus. When closed, `DrawWindow()` returns at once: no ImGui calls, no string formatting.
- Draw only the selected tab's content. Other tabs cost nothing.
- Status text and the "time to on-target" list are refreshed from cached values (a few times a second at most), not rebuilt per frame. Use fixed `char` buffers and `snprintf`, no `std::string` or heap allocation per frame.
- Style (accent colour, opacity) is pushed once per frame with a fixed small set of `PushStyleColor` calls. No per-frame colour maths: derive the colour variants only when the picker changes.
- No extra fonts or font atlas rebuilds. Use the SDK's regular font. UI scale uses `FontGlobalScale`.
- Settings are written to disk only when changed (on widget release), never per frame.
- Measure it: count the UI cost per frame (open and closed) in the existing cost readout and report it in the branch report.

## Decisions (user, 2026-12-21)

4. Approved: Insert shows **only our window**. SDK patch route (skip the SDK's console, menu bar and mod selector),
   not a standalone UI with its own graphics hook.
5. Concrete switch: a `hide_sdk_menus = true` key in the global section of `Retail\mods.ini`, read where
   `ModSDK.cpp` reads `console_key`. Absent or false = SDK unchanged. No change to the mod interface (no ABI change).
6. The old windows (AIM ASSIST PROBE, BOX ESP, AIM NUDGE TEST, AIMBOT) are replaced by the one window. The probe and
   nudge-test windows are no longer reachable from the UI; their code stays in place (not deleted, no cleanup).
7. `Retail\mods\BoneProbe.dll` is a separate mod: Agent 0 moves it out of `mods\` at install time, on the user's word.
8. Saved settings: only the new UI settings (accent, opacity, scale, last tab) go through the SDK settings calls
   (`SetSetting*` / `GetSetting*` in `IPluginInterface.h`, stored in `mods.ini`). Aimbot and ESP values are not saved
   between sessions in this task (they are not saved today either). Saving those is a separate, later task.
9. Out of scope here: the persistent gain cache (separate Agent 1 task, after this one; both touch `AimAssist.cpp`).
