# Custom UI: implementation notes

Spec: `docs/specs/custom-ui.md`. Prompt: `docs/handoff-prompts/agent-1-custom-ui.md`.

- Worktree: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone`.
- Branch: `ui`, off `aimreact` (`b9167162`). Local only, not pushed.
- Commits (all signed):
  - `39d2d7a8` sdk patch
  - `56744d40` aimbot panel split
  - `3ac35fe5` esp panel split, plus `OnDrawUI` drawing the new window
  - `6102b926` the window, wiring and saved settings
  - `94265779` fix: the two Advanced headers had the same ID
- Only the branch head was built. The middle commits were split out of one working tree and don't build on their own.
- Build: `BUILD OK`, no warnings from our files.
  - `_build\x64-Release\Mods\AimAssist\AimAssist.dll` (2,313,728 bytes)
  - `_build\x64-Release\ZHMModSDK\ZHMModSDK.dll` (27,763,712 bytes)
- `dumpbin /imports AimAssist.dll` lists `ZHMModSDK.dll` and `kernel32.dll`. kernel32 is there twice, as
  `kernel32.dll` and `KERNEL32.dll`: two import descriptors for the same DLL, one of them from the static CRT. Nothing
  else.
- Nothing was installed or copied.

## 1. SDK patch

```diff
@@ ModSDK::LoadConfiguration (ModSDK.cpp:443)
+        if (s_Mod.second.has("hide_sdk_menus")) {
+            const auto s_Value = s_Mod.second.get("hide_sdk_menus");
+            m_HideSdkMenus = s_Value == "true" || s_Value == "1";
+        }
@@ ModSDK::OnDrawUI (ModSDK.cpp:1022)
-    m_UIConsole->Draw(p_HasFocus);
-    m_UIMainMenu->Draw(p_HasFocus);
-    m_UIModSelector->Draw(p_HasFocus);
+    // hide_sdk_menus in mods.ini: only the mods' own windows show. Focus (console_key, ui_toggle_key) is handled in
+    // ImGuiRenderer's WndProc, not here, so the keys work the same either way.
+    if (!m_HideSdkMenus) {
+        m_UIConsole->Draw(p_HasFocus);
+        m_UIMainMenu->Draw(p_HasFocus);
+        m_UIModSelector->Draw(p_HasFocus);
+    }
@@ ModSDK.h (private member, src only)
+    bool m_HideSdkMenus = false;
```

- `ModSDK.h` is in `ZHMModSDK/Src`, not `Include/`. Mods never see the `ModSDK` class, so the ABI is unchanged.
- The crash-reporting prompt and the loop over every mod's `OnDrawUI` are untouched.
- The key is parsed the same way as `use_game_cursor` and the other boolean keys next to it, so `1` also counts as on.

### What else depended on the three `Draw` calls (read from the code)

| Call | Besides drawing | Effect with `hide_sdk_menus = true` |
|---|---|---|
| `Console::Draw` (`UI/Console.cpp`) | Draws the log and the command input. Log lines still come in through `AddLogLine` from `Logging.cpp:31` whether or not it draws | No console window and no console commands. Logging to file is unchanged |
| `MainMenu::Draw` (`UI/MainMenu.cpp`) | **It is the only caller of `ModSDK::OnDrawMenu`**, so every mod's `OnDrawMenu` stops running | No mod's menu button appears. AimAssist's `OnDrawMenu` is empty now. BoneProbe's window can't be opened (Agent 0 moves BoneProbe out anyway, decision 7) |
| `ModSelector::Draw` (`UI/ModSelector.cpp`) | Takes `m_ShouldShow`, which is set when **no** mods are active, and then calls `RequestUIFocus()` and opens the list. Its close button calls `ReleaseUIFocus()` | The mod list never auto-opens. Nothing changes with AimAssist active: `m_ShouldShow` is false then |

The keys are handled elsewhere:

- Insert (`console_key`, 0x52 in the user's `mods.ini`) and F11 (`ui_toggle_key`) are handled in
  `ImGuiRenderer.cpp` WndProc (around line 1295 and 1332).
- That handler flips `m_ImGuiHasFocus`, clears the keyboard state and flushes buffered DirectInput events on close.
- None of the three classes reads a key.
- `p_HasFocus` is `m_ImGuiHasFocus`, read in `ImGuiRenderer::Draw` (line 969) before `OnDrawUI`, so hiding the menus
  doesn't change it.
- Other references to the three objects are `GetUIConsole()->AddLogLine` and `GetUIModSelector()->UpdateAvailableMods`
  (`ModLoader.cpp`). Both are data updates, not draws, and they don't change.

## 2. The window (`Mods/AimAssist/Src`)

- `Ui.h` and `Ui.cpp` are new. CMake picks them up through the existing `GLOB_RECURSE Src/*.cpp`, so
  `CMakeLists.txt` is unchanged.
- `DrawWindow`, the three tab functions and the settings functions are `AimAssist` members, defined in `Ui.cpp`.
- The panel bodies stay in `AimAssist.cpp`, split at block boundaries into basic and advanced parts. They use helpers
  from that file's anonymous namespace (`DrawClampedSlider`, `FormatMeasured`, `Describe*`, `BoneFailName`), and moving
  them to `Ui.cpp` would have meant exposing those helpers. See section 5.
- Layout:
  - Window "HITMAN HACKS", 720 x 480 on first use, centred. Position and size are remembered through the SDK's
    `imgui.ini` (`Retail\imgui.ini`, set in the `ImGuiRenderer` constructor).
  - `NoCollapse` and no [x]. With the menus hidden, closing or collapsing our window while focus stays on would leave
    the mouse captured with nothing on screen. `ReleaseUIFocus` only flips the flag and skips the DirectInput flush that
    Insert does. So Insert is the only way to close it.
  - Left column: Aimbot / ESP / Misc as selectables, and "End = panic (aimbot off)" at the bottom.
  - Right side: the selected tab, in a child window, with text wrapped to its width.
  - Bottom: one status line.
- `OnDrawUI` (`AimAssist.cpp:2088`) runs in this order:
  1. Store `m_UiHasFocus` (unchanged rule: the aimbot and the look detour do nothing while it's true).
  2. Set `m_ShowAimbotWindow` (section 3).
  3. Time `DrawWindow(p_HasFocus)`.
  4. The probe's old early return, which is still there: `m_ShowWindow` stays false.

### Old windows to tabs

| Old | New place |
|---|---|
| AIM ASSIST PROBE window (`m_ShowWindow`) | Not reachable. Code kept (`DrawProbeWindow`, the snapshot read and the markers), all gated on `m_ShowWindow` = false |
| AIM NUDGE TEST window (`m_ShowNudgeWindow`) | Not reachable. Code kept (`DrawNudgeWindow` and the nudge logic). `m_NudgeEnabled` can't be ticked any more. The Aimbot checkbox still unticks it, as before |
| BOX ESP: ESP on + counts, Max distance, Box colour | ESP tab, top (`DrawEspControls`, the old window body without Begin/End) |
| BOX ESP: skeleton toggle, colour, thickness, range, reads per frame, note | ESP tab, below (`DrawSkeletonControls`, unchanged up to the old early return) |
| BOX ESP: skeleton counts, reads, time, fails, dump button | ESP tab > Advanced (`DrawSkeletonStats`: the part after the old `if (!s_Enabled \|\| !m_EspEnabled) return;`, same check) |
| new: UI cost per frame | ESP tab > Advanced (`DrawUiCost`) |
| AIMBOT: Look inputs header (names, u_ref, Find look inputs) | Aimbot tab, top. Unchanged, still a collapsing header. It is needed before the Aimbot box can be ticked, and "Look inputs above" still holds |
| AIMBOT: binding-failed line, Aimbot checkbox with the readiness rule, hint, 3 instruction lines | Aimbot tab, basic |
| AIMBOT: FOV, Lock speed, Use head bone + Aim offset + note, Hard lock + note, Auto switch + Retarget delay + Lead + note | Aimbot tab, basic (old order, Range/Strength/Head height taken out) |
| AIMBOT: time-to-on-target list, Dump button | Aimbot tab, basic, at the bottom |
| AIMBOT: aim key state, game aim / shoot cross-checks | Aimbot tab > Advanced |
| AIMBOT: Range, Strength, Head height | Aimbot tab > Advanced |
| AIMBOT: Aim at combo, Check actor type | Aimbot tab > Advanced |
| AIMBOT: full status (`DrawAimbotStatus`: cached gain, last press, tracking, bone, lead, cost, switches, camera) | Aimbot tab > Advanced |
| new | Status line: aimbot on/off, phase and message, last lock's time to on-target and head source, ESP on/off, fps |
| new | Misc tab: accent colour + Reset, window opacity, UI scale, Reset UI settings, keys reminder, build line |

- Every widget keeps its label, range, atomic and lock. The only changes are their order and which function draws them.
- Aimbot and ESP values are still not saved (decision 8).

### Style

- 13 `PushStyleColor` calls before `Begin`, one `PopStyleColor(13)` after `End`:
  - dark window and title bar (window alpha = opacity)
  - accent on: active title, buttons, headers (this includes the selected tab), check marks
  - grey frames
- Popups opened from inside the window (the colour picker) get the same colours. No other window does.
- The accent's three variants are worked out in `UiState::SetAccent`, which runs only at load, on a picker change and
  on reset.
  - The picked colour's luminance is clamped to 0.08 to 0.40, so white text on it stays readable. Luminance is linear,
    so scaling down, or mixing toward white, lands exactly on the limit.
  - Hovered is ×1.25 and active is ×0.8.
  - The raw picked value is what gets saved and shown in the picker. The clamp only applies to what's drawn, so the
    picker doesn't jump under the mouse.
- UI scale: `SetWindowFontScale` on our window, inherited by its child windows. See the deviations.
  - It is applied when the slider is let go of, so the slider doesn't resize while it's dragged.
  - The nav column width scales with it.

### Saved settings

- Section `ui` of the mod's own settings. Keys: `accent_r`, `accent_g`, `accent_b`, `opacity`, `scale`, `tab`.
- The SDK keeps mod settings in **`Retail\mods\AimAssist.ini`**, not `mods.ini`: `ModLoader.cpp:324`,
  `new ModSettings(p_Name, s_ExeDir / "mods")`, and `ModSettings.cpp:51` writes `<dir>/<name>.ini`.
- Read once, in `Init()` (`LoadUiSettings`). Values that aren't finite or are out of range fall back to the default or
  the nearest limit.
- Writing: every `SetSetting*` rewrites the whole file (`ModSettings::SetSetting` → `Save()`). So a change only marks
  the settings dirty. After `End()`, if nothing is held (`!ImGui::IsAnyItemActive()`), `SaveUiSettings` writes only the
  keys that differ from the last write.
  - A slider drag or a picker drag is one write on release.
  - A tab click or a button click is one write.
  - Nothing is written per frame.

## 3. What the aimbot needed from a window being drawn

`m_ShowAimbotWindow` ("AIMBOT window open") is read on the game thread in three places:

| Reader | What it gates | Kept how |
|---|---|---|
| `ReadAimKey` (`AimAssist.cpp:2795`) | Reads our right-mouse action while the window is open even with the aimbot unticked, so the key state shows before arming | `m_ShowAimbotWindow` = **UI has focus and the Aimbot tab is selected**, set every `OnDrawUI`. With the aimbot ticked the key is read anyway (unchanged) |
| `UpdateActorTypeCheck` (2808) | "Check actor type" readout: an actor pass and a type read, only while the window is open and the box is ticked | Same flag. Runs while the Aimbot tab is on screen and the box (Advanced) is ticked |
| `ReadGameAimKey` (2861) | The game's own aim key, shown as a cross-check | Same flag |

- All three are readouts. None of them changes what the aimbot does.
- The aimbot's readiness setup (Find look inputs, the name picks, u_ref) lives in `DrawLookInputs` and
  `DrawNameCombo`. Those are reached from the Aimbot tab's Look inputs header, as before. `m_FindLookInputs` is stored
  only in `DrawLookInputs` (`AimAssist.cpp`, around line 3058).

**Behaviour change to know about.** The old windows kept drawing while the panel was closed, faded to 30% by the SDK,
so the status and the readouts could be watched during play. The new window draws only with focus (spec), so:

- During play there is no on-screen aimbot status. Open the window, or use Dump to log.
- The three readouts above only run while the window is open on the Aimbot tab. With focus on, the game's input is
  blocked, so both key readouts will mostly show "released". The actor-type check still runs (the camera is live).

## 4. UI cost

- It is measured the way the aimbot's cost readout is: `steady_clock` around the `DrawWindow` call in `OnDrawUI`, as
  `duration<float, std::micro>`.
- Each state (open, closed) keeps its own one-second window. Every second it publishes the average, the largest and
  the frame count.
- Shown under ESP > Advanced as "UI cost per frame, window open / window closed". The closed figure is the last full
  second the window was closed.
- **The numbers are not measured yet:** agents don't run the game. The user reads them in test U9 below.
- The open "largest" includes the settings-file write when a Misc control is let go of. For about a second after any
  Misc change it spikes, so read U9 without touching Misc first.
- Expected from the code:
  - Closed: two clock reads and a few adds. No ImGui call, no formatting.
  - Open: the tab's widgets. The Aimbot tab with Advanced open costs the most, because `DrawAimbotStatus` formats
    strings every frame (section 5).

## 5. Deviations from the spec / prompt

1. **The tab bodies are split in place, not moved into `Ui.cpp`.**
   - `DrawAimbotTab` / `DrawEspTab` (in `Ui.cpp`) call `DrawAimbotControls` + `DrawAimbotAdvanced` and
     `DrawEspControls` + `DrawSkeletonControls` + `DrawSkeletonStats` (in `AimAssist.cpp`).
   - Moving the bodies would have meant moving or exposing the anonymous-namespace helpers they use.
   - The splits are at existing block boundaries, and no logic changed.
2. **UI scale doesn't use `io.FontGlobalScale`.**
   - In ImGui 1.92.8 (this build) that field was moved to `style.FontScaleMain`, which is global: it would also scale
     the SDK's windows when `hide_sdk_menus` is off.
   - The window uses `SetWindowFontScale` on itself instead. It doesn't rebuild the font atlas, but 1.92 rasterizes
     glyphs once at each new size, which is why the scale only applies on release.
   - In 1.92.8 `SetWindowFontScale` sits in the obsolete-functions block (`imgui.h:4357`). It is still enabled in this
     build, as is the one-argument `PushFont(ImFont*)` that the SDK and our old windows use.
3. **Not all text is cached.**
   - The status line and the time-to-on-target list are rebuilt every 250 ms into fixed `char` buffers with
     `snprintf` (`FormatStatusLine`, `DrawReactLog` with `ReactText`).
   - The list's lines are still built by the existing `DescribeReactEntry`, which returns a `std::string`. That
     allocates 4 times a second, not per frame.
   - The moved readouts under **Aimbot > Advanced** still allocate every frame: `DrawAimbotStatus`'s
     `FormatMeasured`/`Describe*` calls, and `DescribeActorTypeCheck` when that box is ticked. This is the same per-frame
     cost the AIMBOT window always had, now paid only while Advanced is open. Caching those would have meant rewriting
     the readout.
4. Settings live in `Retail\mods\AimAssist.ini`, not `mods.ini` (the spec says `mods.ini`; the SDK decides the path).
5. `hide_sdk_menus = 1` also turns it on, as with the SDK's other boolean keys.
6. There is no fps in the title bar. It is in the status line, refreshed every 250 ms, so the title never needs
   formatting.
7. `m_ShowEspWindow` was removed: its only uses were the BOX ESP window and its menu button.
8. The commit order isn't exactly the one in the prompt: there are no separate skeleton or "Misc and settings"
   commits. `Ui.cpp` was written in one piece, so the Misc tab and the settings came in with the window commit.

## 6. Self-check

- **Null checks.**
  - The new code dereferences no game pointers.
  - `SDK()` fonts and `ImGui::GetMainViewport()` are used the same way as in the old windows and the SDK's own
    windows.
  - No pointer is kept across frames. `m_AimbotStatus.m_Message` is a string literal, copied under the mutex as the
    old status did.
- **Allocation per frame.**
  - None in `DrawWindow`, the status line, the Misc tab, the ESP tab or `DrawUiCost`.
  - Aimbot basic: none, apart from the 4-times-a-second rebuild of the react list.
  - Aimbot > Advanced: yes, as before (deviation 3).
  - Closed path: none.
- **Writes to game memory:** none.
- **New hooks or game calls:** none. The same three `ZInputAction_Digital` readers run under the same flag (section 3).
- **The aimbot still stops while the UI has focus:**
  - `m_UiHasFocus.store(p_HasFocus)` is still the first line of `OnDrawUI`.
  - `FrameInput::m_HasFocus` and `FindLookDelta`'s focus check are unchanged.
- **Always balanced:**
  - `Begin`/`End` and both `BeginChild`/`EndChild` pairs are called whatever they return.
  - The 13 style colours are popped after `End`.
- **Files touched** (`git diff aimreact --stat`):

```
 Mods/AimAssist/Src/AimAssist.cpp | 289 +++++++++++++++++----------------
 Mods/AimAssist/Src/AimAssist.h   |  30 +++-
 Mods/AimAssist/Src/Ui.cpp        | 341 +++++++++++++++++++++++++++++++++++++++
 Mods/AimAssist/Src/Ui.h          |  69 ++++++++
 ZHMModSDK/Src/ModSDK.cpp         |  15 +-
 ZHMModSDK/Src/ModSDK.h           |   1 +
```

Not touched: aimbot logic, tracking, calibration, bone read, skeleton pose code, other mods, `Include/` headers.

## 7. Untested

- Everything in game, including the cost numbers.
- The font scale on the child windows (nav and tab). `SetWindowFontScale` is called before `BeginChild`, and ImGui
  passes the parent's scale on to child windows, but this wasn't seen running.
- The colour-picker popup's write timing (one write when the drag ends).
- `hide_sdk_menus` absent: the SDK should look exactly as before, plus our window.

## 8. Least sure

- Whether the user will miss the always-on (faded) aimbot window during play. The new window is gone while playing
  (spec: focus only). If they want a small always-on status line, it is a small follow-up: the cached status line
  already exists.
- On the code side, the least sure part is the UI scale reaching the two child windows (test U7 checks it).

## 9. In-game test script: custom UI (build at `94265779`)

Offline, single-player, a Hitman 1 mission (Paris).

### Install (Agent 0 runs this on the user's word; nothing here has been done)

Game folder: `C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail`. Game closed. Earlier backups in that
folder use the `*.bak-<name>` naming.

1. Back up both DLLs:
   - `Retail\ZHMModSDK.dll` → `Retail\ZHMModSDK.dll.bak-preui`
   - `Retail\mods\AimAssist.dll` → `Retail\AimAssist.dll.bak-preui`
2. Copy in the new builds:
   - `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone\_build\x64-Release\ZHMModSDK\ZHMModSDK.dll` →
     `Retail\ZHMModSDK.dll`
   - `...\_build\x64-Release\Mods\AimAssist\AimAssist.dll` → `Retail\mods\AimAssist.dll`
3. In `Retail\mods.ini`, add this line in the `[sdk]` section, under `disable_update_check = true`:
   `hide_sdk_menus = true`
4. Decision 7: move `Retail\mods\BoneProbe.dll` out of `mods\`, if the user agrees.

### Rollback

1. Copy `ZHMModSDK.dll.bak-preui` back over `Retail\ZHMModSDK.dll`, and `AimAssist.dll.bak-preui` back over
   `Retail\mods\AimAssist.dll`.
2. Remove the `hide_sdk_menus` line.
3. `Retail\mods\AimAssist.ini` can be deleted. It only holds the UI's colour, opacity, scale and tab.

### Checks

Before installing, note the fps with the panel closed, standing on the Paris fashion-show floor, ESP on, skeleton on.

**U1. Only our window.**

- Press Insert. Expect one window, "HITMAN HACKS": no top menu bar, no MODS list, no console.
- The mouse moves the cursor, and the camera doesn't turn.

**U2. Closing.**

- Press Insert again. The window goes and the mouse turns the camera again. Do it 5 times.
- The window has no [x] and can't be collapsed (double-clicking the title does nothing).

**U3. Aimbot tab.**

1. Open Look inputs, pick the two names, measure u_ref, tick Aimbot (as before).
2. Change FOV, Lock speed and Lead.
3. Close the window. Hold right mouse on an NPC: the aimbot locks as it did before.
4. Open the window. The time-to-on-target list shows the lock, and the status line reads "last lock: on target in ... ms".
5. Advanced: Range/Strength/Head height, the key cross-checks, Check actor type and the full status are all there.
6. Dump aimbot result to log works.

**U4. Focus rule.**

- With Aimbot ticked and the window open, hold right mouse: nothing turns.
- Close the window and hold right mouse: it locks.

**U5. ESP tab.**

1. ESP on, Max distance, Box colour.
2. Skeleton toggle, colour, thickness, range, reads per frame: each works as before.
3. Advanced shows the skeleton cost lines and the dump button.

**U6. Keys.**

- The first F11 press ever shows the SDK's one-time "Warning" window. `mods.ini` has no `shown_ui_toggle_warning` yet,
  and `hide_sdk_menus` doesn't hide that window: the SDK draws it outside `OnDrawUI`. Tick the box and press Continue.
  That is expected, not a failure.
- F11 hides everything, ESP included. F11 again brings it back.
- With Aimbot ticked, End unticks it, and the status line says panic.

**U7. Misc tab.**

1. Pick a green accent: the title bar, buttons, the selected tab and the headers turn green.
2. Pick pure white, then pure yellow: they're toned down and the white text stays readable.
3. Press Reset next to the colour: red again.
4. Opacity 0.5: the game shows through the window.
5. UI scale 1.5: on release, all text gets bigger, including the left column and the tab, and the left column widens.
6. Reset UI settings: back to red, 0.95, 1.0.

**U8. Persistence.**

1. Set a blue accent, opacity 0.8, scale 1.25, and leave the ESP tab selected.
2. Quit the game. `Retail\mods\AimAssist.ini` has a `[ui]` section with those values.
3. Start the game and press Insert: blue, 0.8, 1.25, on the ESP tab.

**U9. Cost.**

1. ESP > Advanced: note the "UI cost per frame, window open" line.
2. Close the window for at least 2 s, then open it and note the "window closed" line.
3. Close the window and note the fps on the fashion-show floor. Compare with the fps from before installing.

**U10. SDK as before.**

1. Quit. Remove `hide_sdk_menus` from `mods.ini` and start the game.
2. Insert shows the SDK's top bar, console header and mod list as before (no AimAssist buttons in the bar any more),
   plus our window.
3. Put the line back.

### What to paste back

- U9's two cost lines and the two fps numbers.
- Any check that failed, with a screenshot.
- The `[ui]` section of `AimAssist.ini` after U8.

| You see | Meaning |
|---|---|
| Top bar or MODS list still shown with the line in place | The new `ZHMModSDK.dll` isn't the one loaded, or the line is outside `[sdk]` |
| Mouse stuck to the cursor after Insert | Focus handling: report it at once and roll back |
| Scale changes the title only | Child windows don't inherit `SetWindowFontScale` (section 7) |
| Aimbot never locks | Check the Look inputs header is set up. Paste the dump |

**Pass:** U1 to U8 and U10 as described, closed-window fps the same as before, no crash.
