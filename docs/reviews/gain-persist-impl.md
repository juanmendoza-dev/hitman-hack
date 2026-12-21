# Gain persist: implementation notes (Agent 1)

Prompt: `docs/handoff-prompts/agent-1-gain-persist.md`. Date: 2026-12-21.

- Worktree: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone`.
- Branch: `gaincache`, off `ui` (`94265779`). Local only: not pushed, not pushed to `mine`, not installed.
- Commits (all signed, each built with `BUILD OK`):
  - `9b3e8731` cache keyed on the two look names instead of slot indices
  - `6b4c83c6` cache kept across scene loads
  - `0c573b2f` saved to `mods\aimassist.ini`, loaded at startup, deleted on every drop
  - `9374c8dd` readout: "loaded from file" source, and a stored-gain line in the status and the dump
- `git diff ui --stat`: `AimAssist.cpp` 275 lines, `AimAssist.h` 26 lines; 2 files changed,
  281 insertions, 20 deletions. `Ui.cpp` is untouched: the status is drawn in `AimAssist.cpp`.
- Build: `BUILD OK`, exit 0. No `warning C` anywhere; the only warnings are the Rust `binrw` ones from the SDK.
- DLL: `_build\x64-Release\Mods\AimAssist\AimAssist.dll`, 2,353,152 bytes. `ZHMModSDK.dll` unchanged.
- `dumpbin /imports`: `ZHMModSDK.dll`, `kernel32.dll` and `KERNEL32.dll`. That is the same set as the installed `ui`
  build (checked on the installed DLL, read only).
- Nothing ran in the game.

## 1. What the gain depends on: evidence

| Candidate | Verdict | Evidence |
|---|---|---|
| Look slots (`m_HorizontalSlot`, `m_VerticalSlot`) | **Not stable across launches. Keyed on the names instead.** | `FindOrClaimLookSlot` (`AimAssist.cpp`) hands out slots in the order names first give a non-zero value, so the index depends on which input moves first. In the nudge log, `KBMMousePosX` took the slot before `eIAKBMLookHorizontal`. Slots are never cleared within a launch ("Slots fill in order and are never cleared"), so within a launch, and across scenes, slot and name match one to one. The names are the game's action names (`eIAKBMLookHorizontal` / `eIAKBMLookVertical`) and are fixed. Each press compares the stored names with the chosen slots' names. |
| Render FOV | Kept as a key, as before (A1). | Not measured against the gain: no log has two FOVs. It is the existing assumption (`aimbot-impl.md` section 12, "The FOV key assumes"). |
| In-game mouse / aim sensitivity | **Probably matters. Can't be read, so it isn't a key.** | The game has `UI_OPTION_GAME_MOUSE_SENSITIVITY` and `UI_OPTION_GAME_AIM_SENSITIVITY` (`Enums.h:11703-11704`). Nothing in the SDK reads user options. `ZApplication::GetOption` reads the application's options (`SCENE_FILE`), not the player's menu settings, and calling it would be a new game call. Whether the value `ZInputAction::Analog` returns already includes the sensitivity is unknown, so a sensitivity change may or may not change the gain. A test step finds out (G5). |
| u_ref | Doesn't matter. | u_ref only sizes the calibration pulse (`BeginCalibrationRun`). The gain is the turn divided by the input the game took, so the pulse size drops out. |
| Frame rate | No sign it matters. | In the nudge log the per-frame turn under a steady 15-unit pulse changes smoothly (0.988, 0.980, 0.971, 0.963, 0.954, 0.945 deg), while frame times vary from 5 to 7 ms (ms rounding). If the gain scaled with dt, a 5 ms frame would show about 17% less. Weak, since the times are rounded. The existing per-scene cache already assumed fps doesn't matter, and fps varies within a scene. |
| Scene / mission | **Unverified.** | Only one gain measurement exists anywhere: the 2026-12-16 nudge log, -0.06445 / -0.05816 deg per unit, one scene, FOV not logged. The model numbers in `aimbot-impl.md` reuse it. Nothing shows the gain changing between scenes or launches, and nothing shows it staying the same. That is not the prompt's stop condition (no data shows an unexplained change). Test G3 measures it in a second mission and compares. |
| Game build | Key. | PE timestamp of `HITMAN3.exe` (`0x6B128685` = 3.300.1.0, read once by `BoneReader::Init`). |

**Verified from code:** the slot behaviour, that u_ref drops out, that sensitivity can't be read without a game call,
and the settings mechanism (section 2).

**Not verified (needs the game):** the gain across scenes and launches, sensitivity, the FOV dependence.

## 2. Stored key and file layout

The settings file is `Retail\mods\aimassist.ini`. The SDK names it after the mod in lower case; Windows doesn't care
about case. It is written only through `SetSetting` / `RemoveSetting` and read through `GetSetting`. One section, one
key:

```ini
[gain]
stored = v1|6B128685|-0.0644500032|-0.0581600033|47.1234016|eIAKBMLookHorizontal|eIAKBMLookVertical
```

Fields: format `v1` | PE timestamp (hex) | yaw gain | pitch gain (deg per unit) | render FOV at the measurement (deg) |
horizontal look name | vertical look name.

- **One key, not seven:** `ModSettings::SetSetting` and `RemoveSetting` rewrite the whole file on every call
  (`ModSettings.cpp:99-128`). One key means one write per save or delete, and a line that is never half old and half
  new.
- **Written with `std::format("{:.9g}")`, not `SetSettingDouble`:** the SDK's double writer is `std::to_string` (6
  decimals). `{:.9g}` gives a float back bit for bit.
- **The build is the PE timestamp, not "3.300.1.0":** reading the file version needs `GetFileVersionInfo`
  (`version.dll`), which the imports rule forbids. The timestamp is already read for the head bone. It changes with
  every build, so a game update discards the line.
- **The names are stored only if they hold letters, digits and `_`** (47 characters at most). Then `|`, `=`, spaces
  and `;` can't break the line.

**Scratch test** (`gaintest.cpp`, session scratchpad, not committed): the parse and check helpers, copied verbatim from
`AimAssist.cpp`, plus the SDK's own mINI writer and reader.

- Write and read back gives exactly the same line, and the floats come back exactly.
- 21 bad lines rejected, each with its reason: empty, `v2`, other build, too few or too many fields, NaN, inf, 0,
  1e-5, -2, FOV NaN / 0.5 / 200, trailing junk, a leading space, bad hex, empty name, a space or `=` in a name, a
  48-character name, garbage.
- A positive-sign gain and a 47-character name are accepted.
- Compiled with `/W4`: no warnings.

## 3. Life of a stored gain

- **Startup** (`OnEngineInitialized`, after the PE timestamp is read and before the frame update is registered, so the
  game thread can't touch the cache yet): `LoadStoredGain`.
  - Valid line: the cache holds it with the note "loaded from file", and `m_FromFile` is set.
  - Invalid line: ignored and deleted (one write).
  - No line: logged, nothing else.
- **First press after a load:** `StartAimbot` compares the stored names with the chosen slots' names. If they match,
  the press is a cached press, exactly as a cache measured this launch:
  - locks on the press frame (no settle wait, no calibration, no twitch);
  - soft start (1 deg a frame until the turn fits 0.5 to 2x);
  - FOV check at the end of the aim-in;
  - every tracking stop.
  - The source reads "loaded from file".
- **Accepted measurement** (`KeepMeasuredGain`, from `StepAimbotCalibration`): into the cache, and a save is queued.
  - If the gain can't be stored (FOV unknown, out of range, odd name, build unknown), it stays in the cache for this
    launch only. The old line is deleted, so the file never holds a gain other than the cache's.
- **Any drop** (`DropCachedGain`): clears the cache. If the file holds a line, or a save is queued, a delete is queued
  instead.
- **Writes:** `FlushGainFile` runs in `UpdateAimbot` on the first frame no press runs. It makes one `SetSetting` or
  `RemoveSetting` call. A save followed by a drop in the same press ends as a delete. Never per frame: the call only
  happens when a write is queued, and each one clears the queue.
- **Scene load:** a press in progress stops (unchanged, `FindStopReason`). The cache stays.

## 4. Every place a stored gain is validated or dropped

| Where | Condition | Action | File |
|---|---|---|---|
| `LoadStoredGain` | no `[gain] stored` line | no cache, "nothing stored" | untouched |
| `LoadStoredGain` | PE timestamp of the running game not read (0) | ignored, "game build unknown" | **left** (it can't be judged) |
| `LoadStoredGain` | not `v1`, wrong field count, a number doesn't read whole | ignored | deleted |
| `LoadStoredGain` | PE timestamp differs (game updated) | ignored | deleted |
| `LoadStoredGain` | a gain NaN, inf, or \|g\| outside 1e-4 to 1 deg per unit | ignored | deleted |
| `LoadStoredGain` | FOV NaN or outside 1 to 170 deg | ignored | deleted |
| `LoadStoredGain` | a name empty, over 47 characters, or not `[A-Za-z0-9_]` | ignored | deleted |
| `StartAimbot` (every press) | stored names ≠ the chosen look names | not used; this press calibrates | replaced or deleted by that measurement's result |
| `StepAimIn` (end of aim-in) | render FOV over 10% from the stored FOV | press stops, cache dropped | deleted |
| `StepSoftStart` | turned the wrong way at the start (ratio ≤ -0.5) | press stops, cache dropped | deleted |
| `StepTracking` | look input not consumed | press stops, cache dropped | deleted |
| `StepTracking` | gain no longer fits (progress ratio) | press stops, cache dropped | deleted |
| `StepTracking` | turned away 6 frames (growth stop) | press stops, cache dropped | deleted |
| `StepTracking` | view shaking (4 sign changes in 16 frames) | press stops, cache dropped | deleted |
| `StepAimbotCalibration` | not kept: mouse moved / shot within 1 s / names not ready | cache dropped | deleted |
| `KeepMeasuredGain` | accepted, storable | cache = new gain | saved (overwrites) |
| `KeepMeasuredGain` | accepted, not storable | cache = new gain, this launch only | old line deleted |

Removed: `DropCachedGain("dropped: new scene")` in `UpdateAimbot`. Nothing else changed in any stop.

## 5. How each existing stop works on a stored gain

A loaded gain goes through the same path as a gain cached earlier in the launch. `m_Aimbot.m_Cached` is true, and
`LockTarget` copies the gain into `s_Result.m_GainYaw` / `m_GainPitch`. Every check reads those, so none of them can
tell where the gain came from. The only difference is the source text. Each stop's threshold and code are unchanged
(`git diff ui` touches none of them). Each one that drops the cache now also deletes the line, through
`DropCachedGain`.

- **Soft start:** runs on every cached press (`m_Verified = false` in `LockTarget`). So a stored gain with the wrong sign
  is held to 1 deg a frame and stops "turned the wrong way at the start". Table F of `aimbot-impl.md` 13.3: 34 of 36
  runs stopped that way, swing 2.2 deg.
- **FOV key:** a stored FOV is always finite (checked at save and at load). So unlike a cache measured with the FOV
  unknown, a stored gain can't skip the `StepAimIn` check. The check still passes if the *current* FOV reads NaN; that
  is unchanged.
- **Progress, growth, shaking, not consumed:** unchanged, fed with the stored gain.
- **Release, untick, End, focus, pause, scene clear, target and camera stops:** unchanged. They never dropped the
  cache, and still don't.

## 6. Readout

- Status, under "Cached gain": `Stored gain (mods\AimAssist.ini): <state>[: <reason>]`. The states:
  - `nothing stored`
  - `this gain (loaded at startup)`
  - `this gain (written when the press ends)`
  - `ignored and deleted at startup: <reason>`
  - `ignored at startup: game build unknown ...`
  - `not saved: <reason>`
  - `deleted: <drop note>`
  - `stored gain rejected, deleted: <drop note>` (a loaded gain that failed a stop)
- "Gain used" and the reactivity log show `loaded from file` as the source on presses that used it.
- Cache note after a load: `loaded from file`. After a measurement: `measured, kept across scenes` (was
  `measured this scene`).
- The dump (`LogAimbot`) gets one line, `stored gain (mods\AimAssist.ini): ...; cache names H / V`.
- The loader log gets one line at startup (loaded / ignored and why / none) and one per write.

## 7. Self-check

- **Null checks:**
  - `StartAimbot`: both `FindReadyName` results are checked before the `IsSameName` derefs.
  - `KeepMeasuredGain`: both checked; if not, "not kept".
  - `LoadStoredGain`: no pointers. It works on a `std::string` copy of the setting, and `CopyActionName` gets
    NUL-terminated copies.
  - `ParseStoredGain`: views into that string, used only inside the call.
- **No pointers kept across frames:** `GainCache` holds values (two `ActionName` arrays) and string literals.
- **No allocation in per-frame code:**
  - `FlushGainFile` (allocates: `std::format`, `ZString`) runs only when a write is queued.
  - `LoadStoredGain` runs once.
  - The new status line uses literals.
  - The status copy grows by two fixed 60-byte names (a memcpy).
- **File written only on an accepted measurement or a drop, never per frame:** `m_GainFileOp` is set only by
  `KeepMeasuredGain` and `DropCachedGain`, and cleared by the flush. A press that drops the cache calls
  `DropCachedGain` once, then stops.
- **Game thread only:** the cache, the queued write and the flush. `LoadStoredGain` runs before the frame update is
  registered. `ModSettings` locks its own map, so the UI's render-thread writes can't tear ours.
- **No writes to game memory, no new hooks, no new game calls.**
- **Imports unchanged.**
- **Files touched** (`git diff ui --stat`): `Mods/AimAssist/Src/AimAssist.cpp`, `Mods/AimAssist/Src/AimAssist.h`.

## 8. Deviations

1. **Build key is the PE timestamp, not the version string "3.300.1.0".** Why: the imports rule (section 2).
2. **One packed key instead of separate keys.** Why: one write per save, nothing half-written.
3. **Writes wait for the press to end** instead of happening at the accept. Why: a whole-file rewrite on the frame
   tracking starts would be a hitch mid-lock. Cost: the frame update runs in play mode only, so the queued write waits
   until the first play frame with no press. A press that is still running when the user pauses (Esc while holding
   right mouse) is stopped only when play resumes. Quitting the game from that pause menu, or from any menu before
   another play frame, loses the queued write. That can happen in normal play. A lost save means one calibration next
   launch. A lost delete means the bad gain is loaded once more, held by the soft start, stopped and deleted again.
4. **A line that can't be judged (PE timestamp unread) is left in the file,** not deleted: the prompt's "invalid" means
   invalid, and this one might be fine.
5. **Every drop deletes the line,** including FOV-mismatch and "not kept" drops. The file always mirrors the cache.
   After scoping, the scoped measurement replaces the hip one, and the next unscoped press measures again (one
   twitch), as before.
6. **Optional per-FOV store: not built.** Two reasons:
   - No data on how gain scales with FOV; there is one measurement, at one FOV.
   - A cached press picks its gain on the press frame, while the FOV it must match is known only at the end of the
     aim-in. Choosing an entry at the press would mean guessing that FOV.

## 9. Untested

- Everything in the game. Startup load, the first press of a launch, mission change, sensitivity change, scope: G1 to
  G6.
- Whether the gain is the same in another mission and another launch (G2, G3).
- Whether the in-game sensitivity changes the gain at all (G5).
- What `aimassist.ini` looks like after a UI write and a gain write in the same session. Both go through the same
  `ModSettings` map, so both sections should survive (the mINI round trip in the scratch test keeps both).

**Not changed, but it stands between the user and "tick and go":**

- The Aimbot tickbox stays greyed until both look names and u_ref are there.
- That needs "Find look inputs" ticked (it is off at every launch, `AimAssist.h:770`) and about 30 frames of sideways
  mouse, every launch.
- A stored gain doesn't change that: u_ref is still required at the press (`StartAimbot`), though a cached press never
  uses it.
- Saving "Find look inputs", or skipping u_ref when a gain is cached, is another setting and outside this prompt.

## 10. Least sure

**A sensitivity change within about 2x of the stored gain is never caught, and now it lasts across launches.**

- The soft start passes ratios from 0.5 to 2.
- Table F in `aimbot-impl.md` 13.3: a gain 0.5x or 2x off gives no stop. The lock is slower or quicker, with up to
  0.4 deg of swing.
- Before, such a gain lived until the next scene. Now it lives until a stop drops it or the user deletes the line.
- If the sensitivity setting does change the gain (G5 tells), the fix is to delete the `stored` line after changing
  sensitivity. Or a later task could key on the setting, if a way to read it is found.

## 11. In-game test script: gain persist (build at `9374c8dd`)

Offline, single-player, Hitman 1 missions: Paris, then Sapienza.

### Install (Agent 0 runs this on the user's word; nothing here has been done)

Game folder: `C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail`. Close the game first.

1. Back up `Retail\mods\AimAssist.dll` → `Retail\AimAssist.dll.bak-pregain`.
2. Copy `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone\_build\x64-Release\Mods\AimAssist\AimAssist.dll`
   → `Retail\mods\AimAssist.dll`.
3. `ZHMModSDK.dll` and `mods.ini` stay as they are.

**Rollback:**

1. Copy `AimAssist.dll.bak-pregain` back.
2. Delete the `[gain]` section from `Retail\mods\aimassist.ini`. The old build ignores it anyway.

### Before each launch that needs "no stored gain"

Open `Retail\mods\aimassist.ini` in Notepad with the game closed. Delete the `[gain]` line and the
`stored = ...` line under it. Leave `[ui]` alone. Save.

### Each launch: the look-input setup (unchanged)

1. Load into the mission.
2. Open the window (Insert), Aimbot tab, open "Look inputs", and tick "Find look inputs".
3. Close the panel and move the mouse sideways for a second or two.
4. Open the panel again and tick "Aimbot". It stays greyed until the names and u_ref are there.

### Checks

**G1. First use ever: one calibration, then saved.**

1. Delete the `[gain]` lines.
2. Launch, Paris, do the setup.
3. Before pressing, the status shows `Stored gain (mods\AimAssist.ini): nothing stored`.
4. Stand still, put an NPC 10 to 20 m away near the crosshair, hold right mouse, hands off the mouse.
5. Expect the usual short twitch (calibration), then the lock. "Gain used ... (measured this press)".
6. Let go. The status reads `Stored gain ...: this gain (written when the press ends)`.
7. The loader log has `[AimAssist] stored gain: saved, v1|...`.
8. Write down the yaw / pitch / FOV numbers from "Cached gain".
9. Alt-tab and open `aimassist.ini`: a `[gain]` section with `stored = v1|6B128685|...`.

**G2. Relaunch: no twitch.**

1. Quit the game fully and launch again. The loader log has `[AimAssist] stored gain: loaded, yaw ... pitch ...`.
2. Paris, do the setup. The status shows `Cached gain: ... (loaded from file)` and
   `Stored gain ...: this gain (loaded at startup)`.
3. Press on an NPC. Expect **no twitch**: it turns smoothly onto the head from the first frame, at most 1 deg a frame
   until the soft start ends. "Gain used ... (loaded from file)".
4. Press 3 or 4 more times on different NPCs. No stop, and the source stays "loaded from file".
5. Press "Dump aimbot result to log". The log line `stored gain (mods\AimAssist.ini): this gain (loaded at startup); cache names
   eIAKBMLookHorizontal / eIAKBMLookVertical`.

**G3. Another mission: no twitch, then the comparison.**

1. Exit to the menu, load Sapienza, and do the setup. The stored gain is still there.
2. Press on an NPC. No twitch, source "loaded from file", no stop over a few presses.
3. Then the measurement for the evidence:
   - quit the game, delete the `[gain]` lines, launch;
   - Sapienza, setup, press once (it calibrates);
   - write down the new yaw / pitch / FOV (call it G3b).
4. The verdict waits for G4 step 4, which measures the hip gain a second time in the same mission and launch. That
   gap (G3b against G4's step 4) is how much two measurements differ anyway. G1 against G3b counts as "the same" only
   if its gap is about that size or smaller. A clearly bigger gap at the same FOV means the gain depends on the
   mission: report it, and stop relying on the stored gain until that is discussed.
5. Weak extra check: the 2026-12-16 nudge log measured -0.06445 / -0.05816. That used another method (one axis at a
   time) at an unknown FOV, so it only has to be close, not equal.

**G4. Scope in and out.** Same launch as G3b, Sapienza, same pistol.

1. With a stored gain, take a sniper rifle or use precision aim, and press.
2. Expect `stopped: render FOV differs from the cached gain's`, with
   `Stored gain ...: stored gain rejected, deleted: dropped: render FOV changed ...`.
3. Press again (scoped): one calibration twitch, then saved at the scoped FOV.
4. Back to the pistol unscoped and press: the FOV stop again, then the next press calibrates and saves at the hip FOV.
   Write down this "Cached gain" yaw / pitch / FOV (G4b): it is the repeatability floor for G3.
5. That is today's behaviour, now also in the file.

**G5. Change the in-game mouse sensitivity.** Do this one last.

1. With a stored gain (and the numbers from G1), go to Options and move mouse sensitivity (and aim sensitivity) a long
   way, e.g. from the middle to near the top. Note the before and after values.
2. Back in the mission, press on an NPC. Possible outcomes:
   - **a stop**: "gain no longer fits", "view shaking" or "turned the wrong way". The stored line is deleted, and the
     next press calibrates and saves the new gain.
   - **no stop, but a slower or jumpier lock**: the gain is off by less than 2x. The line stays. Delete the `[gain]`
     lines, relaunch, calibrate once, and compare the new numbers with G1's. That shows how much sensitivity moved the
     gain.
   - **no change at all**: the game applies sensitivity before our hook. To confirm, delete the lines, calibrate
     again: the numbers should match G1's.
3. Put the sensitivity back afterwards. If the gain changed, delete the `[gain]` lines once more.

**G6. A bad stored line gets deleted.**

1. Game closed. In `aimassist.ini` change the `6B128685` in the `stored` line to `6B128686`. Save and launch.
2. The loader log says `stored gain: ignored and deleted, saved under another game build (line: ...)`.
3. The status shows `Stored gain ...: ignored and deleted at startup: saved under another game build`.
4. The `[gain]` line is gone from the file.
5. The first press calibrates (twitch) and saves.

### What to paste back

- The "Cached gain" numbers (yaw, pitch, FOV) from G1, G3b and G4b, and G5's after-change numbers if you measured them.
- G5's outcome (a, b or c) with the sensitivity values before and after.
- The `[AimAssist] stored gain:` lines from `ZHMModLoader.log`.
- A "Dump aimbot result to log" for any press that stopped, and for G2's first press.
- The `[gain]` section of `aimassist.ini` at the end.

| You see | Meaning |
|---|---|
| Twitch on the first press after a relaunch | The line wasn't loaded. Check the startup log line and the status's stored-gain line |
| `ignored at startup: game build unknown` | The PE timestamp read failed (head bone is off too). Report the log |
| "turned the wrong way at the start" on G2 | The stored gain's sign doesn't fit this launch. It is deleted. Report the dump |
| G1 vs G3b gap clearly bigger than G3b vs G4b, same FOV | The gain depends on the mission. Report it; persisting would be wrong |
| Aimbot tickbox greyed | The look-input setup hasn't finished (names or u_ref). Move the mouse sideways with the panel closed |

**Pass:**

- G1 calibrates once and saves.
- G2 and the first part of G3 lock with no twitch.
- G4 behaves as today.
- G6 deletes the bad line.
- G1 and G3b differ by no more than G3b and G4b do.
- G5 is understood (any outcome is information).
