# Aimbot ready (tick and go): implementation notes (Agent 1)

Prompt: `docs/handoff-prompts/agent-1-aimbot-ready.md`. Date: 2026-12-21.

- Worktree: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone`.
- Branch: `ready`, off `gaincache` (`9374c8dd`). Local only: not pushed, not installed.
- Commits (all signed, each built with `BUILD OK`):
  - `e1cff424` u_ref stored in the ini next to the gain, used until the live median has 30 frames
  - `6939b64f` with Aimbot ticked, the detour records the two look names itself (no "Find look inputs")
  - `12b30346` half-size calibration pulses on a stored u_ref, and the stored u_ref is dropped if its pulse isn't consumed
  - `3bd00bc7` Aimbot box tickable whenever the aim key is bound, a plain "what's missing" line, Look inputs moved
    under Advanced
  - `f755878e` readout wording: "N live sideways frames, 30 needed"
  - `eca0163d` the lower bound's comment: at 0.5 a halved pulse is already under the 0.05 deg floor
- `git diff gaincache --stat`: `AimAssist.cpp` 478 lines, `AimAssist.h` 42 lines; 2 files changed, 479 insertions,
  41 deletions. `Ui.cpp` is untouched: the checkbox and the status are drawn in `AimAssist.cpp`.
- Build: `BUILD OK`, exit 0. No `warning C` anywhere.
- DLL: `_build\x64-Release\Mods\AimAssist\AimAssist.dll`, 2,380,800 bytes. `ZHMModSDK.dll` unchanged.
- `dumpbin /imports`: `ZHMModSDK.dll`, `kernel32.dll`, `KERNEL32.dll`. Same set as `gaincache`.
- Nothing ran in the game.

## 1. What the checkbox needed, and how each need is met now

| Need (old `s_IsReady`) | Before | Now |
|---|---|---|
| Aim key bound | Required | Still required. It is now the **only** condition for ticking the box. |
| Both look names in Ready slots | The detour recorded only with "Find look inputs" on. Names got a slot only on a non-zero value (a mouse move). | With Aimbot ticked, the detour checks every call's name against the two look names (section 3). Those two get their slot on their first call, even at value 0. The game calls both every frame: the 2026-12-16 dump shows `calls/frame 1.0` at `peak 0`. So both are there one game frame after the tick, with no mouse move. `ChooseDefaultName` picks them as before. |
| The two names differ | Combo boxes | Unchanged. Only the Advanced combos can make them equal. |
| u_ref > 0 | Live median only, sampled only with "Find look inputs" on | Effective u_ref (`UpdateAimbotURef`, every frame): the live median once it has 30 frames, else the stored u_ref if it was measured on the chosen horizontal name. The live median is now also sampled while Aimbot is ticked. |

Not ready is allowed: the box ticks, recording and sampling start, and a press stops at once with
`not ready: move the mouse sideways a little, then hold right mouse` (detail: `look names not seen yet` or
`u_ref not measured yet (30 sideways frames)`). Nothing is published, so nothing turns.

The old Look-inputs controls (Find look inputs, the table, the two combos, the u_ref line, the dump button) moved
unchanged into the Aimbot tab's Advanced section, under the header
"Look inputs (debugging: Aimbot finds the names and u_ref by itself)". The nudge test and the dump still use them.

**A name chosen in the combos still wins.** `FindWatchedSlot` checks the chosen slots' names first, and
`ChooseDefaultName` only fills an empty choice.

## 2. Stored u_ref: format, validation, drops

### Format

```ini
[gain]
stored = v1|6B128685|...           ; the gain, unchanged
uref = u1|6B128685|30|eIAKBMLookHorizontal
```

Fields: format `u1` | `HITMAN3.exe` PE timestamp (hex) | u_ref (the look name's units per frame, `{:.9g}`) | the
horizontal look name it was measured on.

- **A sibling key, not part of the gain line.** `DropCachedGain` deletes `[gain] stored` on every drop, including the
  routine scope-FOV stop. If u_ref lived in that line, one scoped press would lose it, and the next launch would need
  the mouse move again. The gain doesn't depend on u_ref (gain-persist notes, section 1), so their lifetimes are kept
  apart.
- **Keyed on the PE timestamp**, like the gain. A game update could change the input units.
- **Keyed on the horizontal name**, because u_ref is that name's per-frame value. It is used only while the chosen
  horizontal name is the same.
- `RemoveSetting` erases only the key (`ModSettings.cpp:113-128`), so the gain line and `[ui]` stay.

### Bounds: 0.5 to 120

Only one u_ref is on record: **30** (2026-12-16 nudge log, 128 frames, frame times 5 to 7 ms, about 165 fps). Nothing
shows how it varies between sessions, so the bounds come from what the value does. The calibration pulse turns
`pulse x |g|` per frame, with g = -0.0645 / -0.0582 deg per unit on record.

- **Lower, 0.5:** a halved pulse on a stored value is 0.25 u_ref. At 0.5, over 6 frames at the recorded gains, that
  turns 0.048 deg (yaw) and 0.044 deg (pitch), under the 0.05 deg "not consumed" floor. A smaller value couldn't
  calibrate. A stored 0.5 is loaded, but its first calibrating press stops "not consumed", which deletes it. At 0.6 the
  halved pulse turns 0.058 / 0.052 deg, just over the floor.
- **Upper, 120:** 4x the record, which is the same hand at about 40 fps. The halved pulse is then 30 units, 1.94 deg a
  frame at the recorded gain: twice a normal pulse, and the same as the user's own slow move at u_ref 30.
- A live median outside the bounds is still used for that launch. It just isn't stored (section 4).

### Every place a stored u_ref is validated, used or dropped

| Where | Condition | Action | `aimassist.ini` |
|---|---|---|---|
| `LoadStoredURef` (startup) | no `[gain] uref` | nothing stored | untouched |
| `LoadStoredURef` | PE timestamp of the running game not read | ignored, "game build unknown" | **left** (can't be judged; same as the gain) |
| `LoadStoredURef` | not `u1`, wrong field count, a number doesn't read whole | ignored | deleted |
| `LoadStoredURef` | PE timestamp differs | ignored | deleted |
| `LoadStoredURef` | u_ref NaN, inf, ≤ 0, or outside 0.5 to 120 | ignored | deleted |
| `LoadStoredURef` | name empty, over 47 characters, or not `[A-Za-z0-9_]` | ignored | deleted |
| `UpdateAimbotURef` (every frame) | chosen horizontal name ≠ stored name | not used (u_ref "none" until the live median) | untouched |
| `UpdateAimbotURef` | live median has 30 frames | live replaces stored in use | see the next two rows |
| `QueueURefSave` | live > 5% off the value last written (or none written), ≥ 60 s since the last queued write, storable | stored := live | **saved** when no press runs |
| `QueueURefSave` | same, but the live value is out of bounds, the name can't be stored, or the build is unknown | stored value dropped, "not saved: reason" | deleted if it held a value |
| `StepAimbotCalibration` | "look input not consumed" on a press that used the stored u_ref | stored value dropped, "deleted: a calibration pulse sized from it didn't turn the camera" | deleted |
| `FlushURefFile` | a write is queued and no press runs and no gain write this frame | one `SetSetting` or `RemoveSetting` | written |

**Writes:**

- At most one u_ref write is queued per minute. The comparison is against the value last written, not last frame's
  median, so a median that wobbles by one unit (3% at 30) never writes.
- The write waits for a frame with no press and no gain write, so one frame never rewrites the file twice.
- Worst case: one write a minute while the median keeps moving more than 5%.
- Typical case: one write on the first launch, then none while the value stays within 5%.

### Off-game harness (`ureftest.cpp`, session scratchpad, not committed)

The u_ref constants and the helpers (`CopyActionName`, `IsSameName`, the two default `ActionName`s, `IsStorableName`,
`ReadWholeFloat`, `FindStoredURefProblem`, `StoredURefLine`, `ParseStoredURef`) were copied verbatim from
`AimAssist.cpp` with `sed`. The SDK's own mINI does the file side. Compiled with `cl /W4 /O2 /std:c++latest`: no
warnings.

- **Round trip:** written in the `FlushURefFile` format next to a `[ui]` key and a `[gain] stored` line, through
  mINI to disk and back, then judged as `LoadStoredURef` does.
  - Six values: 30, 0.5, 120, 31.4159271, 1.33333337, 87.123456.
  - Each line comes back identical, each float bit for bit, and the other two keys survive.
- **28 lines judged, all as expected.**
  - Loaded: `30`, `0.5`, `120`, `1e1`, lower-case hex, another storable name, a 47-character name.
  - Rejected, each with its reason:
    - empty, `u2`, `v1`, `garbage`: another version;
    - wrong build;
    - too few or too many fields;
    - `nan`, `inf`, `-30`, `0`, `0.49`, `120.01`, `300`: out of range;
    - `30x`, ` 30`, a bad hex, an empty build: a number doesn't read;
    - an empty name, a space or `=` in the name, a 48-character name: unreadable name.

## 3. Detour cost, ticked against unticked

`ZInputAction_Analog` runs on every analog input call, every frame.

| State | Per call | Source |
|---|---|---|
| Aimbot, Find and the output all off | 3 atomic loads, return `Continue` (was 2) | code |
| **Aimbot ticked, Find off, no press** | 3 atomic loads, null checks, `CopyActionName` (up to 47 bytes, FNV hash), then `FindWatchedSlot`: up to 4 hash + length compares. A non-matching name returns `Continue`. **15.6 ns per call** for name copy plus 4 compares. | harness: 20 realistic action names × 2,000,000 rounds, `/O2`, this PC |
| Ticked, one of the two look names | the above, plus `CallOriginal` (the game's own work, which `Continue` would do anyway), one relaxed `fetch_add` and one `StoreMax` | code |
| A press (output live) | unchanged from `gaincache` (`FindLookDelta`), plus the same 4 compares | code |

- No allocation, no ImGui, no lock, no game call besides the original.
- `FindOrClaimLookSlot`'s scan of up to 64 slots runs only until each default name's slot index is cached
  (`WatchDefaultName`, once per name per launch). After that, recording is O(1).
- **Per frame:** calls × 15.6 ns. The total number of analog calls per frame is not known, since the table only counts
  recorded names. 50 calls would be 0.8 µs, and 200 would be 3.1 µs.
- The in-game fps comparison (R6) is the confirmation.
- **Against the prompt's limit** ("a name copy and a compare"): I read "a compare" as integer hash-and-length compares
  against the look names. There are up to 4: the two chosen names (so a combo pick wins), then the two defaults. Each
  `FindReadyName` before them is one atomic load. That is why I didn't stop. If Agent 0 wants it tighter, use one
  compare per axis: the chosen name if its slot is ready, else the default.

## 4. What u_ref does, and a wrong stored u_ref

### Correction to the prompt

The prompt says u_ref "caps injected input, sizes the calibration pulses and the lock loop". In the aimbot, only the
calibration pulses use it.

- `s_Result.m_URef` reaches only `BeginCalibrationRun`, through `LockTarget`.
- Tracking caps the turn in degrees with the lock speed: `u = v / g`, "no u_ref cap" (`StepTracking`; `aimbot-impl.md`
  section 13).
- The u_ref cap in `ComputeLookOutput` is the nudge test's closed loop only. The nudge still uses the live median only
  (`m_URef` unchanged).

So a stored u_ref matters only on a press that **calibrates**:

- the first press ever;
- a press after a gain drop (scope FOV, a tracking stop, "not kept");
- a press whose chosen names don't match the stored gain's.

With a stored gain the press doesn't calibrate, and u_ref isn't used at all.

### Model (`pulse_model.py`, scratch)

Per-axis turn of one calibration pulse. It follows `StepCalibrationRun`: the pulse is sent while fewer than 6 frames
have gone and the visible turn is under 2 deg, and a frame's input shows L frames later. Real u_ref 30, |g| 0.0645.
Each cell is frames sent and degrees turned.

| Stored / real | L | Normal pulse (0.5 u_ref) | Halved (0.25 u_ref, stored only) |
|---|---|---|---|
| 0.25 | 1 / 2 / 3 | 6, 1.45 / 6, 1.45 / 6, 1.45 | 6, 0.73 (all) |
| 0.5 | 1 / 2 / 3 | 5, 2.42 / 6, 2.90 / 6, 2.90 | 6, 1.45 (all) |
| **1 (right)** | 1 / 2 / 3 | **3, 2.90 / 4, 3.87 / 5, 4.84** | **5, 2.42 / 6, 2.90 / 6, 2.90** |
| 2 | 1 / 2 / 3 | 2, 3.87 / 3, 5.80 / 4, 7.74 | 3, 2.90 / 4, 3.87 / 5, 4.84 |
| 4 (120 stored, 30 real) | 1 / 2 / 3 | 1, 3.87 / 2, 7.74 / 3, 11.61 | 2, 3.87 / 3, 5.80 / 4, 7.74 |
| 10 | 1 / 2 / 3 | 1, 9.68 / 2, 19.35 / 3, 29.03 | 1, 4.84 / 2, 9.68 / 3, 14.51 |

The normal-pulse row at 1 matches `aimbot-impl.md`'s 2.9 / 3.9 / 4.8 deg, and the 10x row its "about 19 deg".

### What catches it

- **Too small:** a small, slow twitch. Below about 0.3x the turn nears the 0.05 deg floor and the press stops with
  "look input not consumed". That stop now also deletes the stored u_ref, if the press used it. The gain is measured
  from the input the game consumed, so it is right either way.
- **Too big:** the existing 2 deg pulse stop ends the pulse, but only after the lag. The gain is still right, because
  g is the consumed input against the turn. Tracking then turns onto the head under the lock speed and the soft start.
  - The total-turn stop (2x FOV + 20 deg, 50 deg at the default FOV) is far away.
  - So nothing but the 2 deg pulse stop bounds the overshoot. Without a guard, 4x gives up to 11.6 deg per axis and
    10x up to 29 deg.

### Guard added

A press whose u_ref is the stored one (no 30 live frames yet) sends **half-size pulses**
(`c_StoredURefPulseFactor = 0.5`, in `LockTarget`).

- It is in the pulse size only. No stop threshold changed.
- It halves the overshoot of a stored value that is too big: 4x drops to 7.7 deg at L = 3, and 10x to 14.5.
- With a stored value that is right, the twitch gets smaller (2.4 to 2.9 deg). The gain is then measured over a 1.5 to
  2.9 deg turn instead of 2.9 to 4.8. The soft start and the progress, growth and shaking stops catch a gain that
  came out wrong, as before.
- The upper bound of 120 keeps the stored/real ratio at 4 or less while the user's real u_ref is 30 or more.

**What is left:**

- A 10x ratio within bounds needs a real u_ref of 12 or less: about 10x the fps, a much lower DPI, or a sensitivity
  change if the game scales the value.
- It would still give a 10 to 15 deg twitch at L = 2 to 3, on one press, with no stored gain.
- That press measures the gain correctly. Live sampling replaces the stored u_ref after 30 sideways frames of normal
  play.

## 5. Readout

All on existing lines; no new window.

- **Under the Aimbot box** (`DrawAimbotReadiness`). One of:
  - `Ready: look names eIAKBMLookHorizontal / eIAKBMLookVertical, u_ref 30 (measured live, 128 frames).`
  - `Ready: ..., u_ref 30 (stored; the live value takes over at 30 sideways frames, 12 so far).`
  - `Not ready: close the panel, move the mouse sideways a little, then hold right mouse (look names not seen yet).`
  - `Not ready: ... (u_ref: 12 of 30 sideways frames).`
  - Unticked and not ready: `Tick it, close the panel (Insert) and hold right mouse. The first time ever, move the
    mouse sideways a little before holding right mouse.`
- **Window status bar:** when the box is ticked, nothing has been pressed yet and it isn't ready:
  `Aimbot on | idle, not ready: move the mouse sideways a little, then hold right mouse | ...`. After a press that
  wasn't ready: `stopped, not ready: ...`.
- **Advanced, status block**, next to the gain lines:
  - `u_ref now: 30 (measured live; 128 live sideways frames, 30 needed, ...)`
  - `Stored u_ref (mods\AimAssist.ini): <note>[: reason]; value 30 for eIAKBMLookHorizontal`. The note is one of:
    `nothing stored`, `loaded at startup`, `ignored at startup`, `ignored and deleted at startup`,
    `the live median (written when no press runs)`, `the live median (saved)`, `not saved`, `deleted`.
  - After a press: `u_ref this press: 30 (stored, calibration pulses halved)` or `(measured live)`.
- **Dump** (`LogAimbot`): `names ... u_ref 30 (stored)`, and a line
  `u_ref now: ... ; stored u_ref (mods\AimAssist.ini): ...`.
- **Loader log at startup:** `stored u_ref: loaded, 30 for eIAKBMLookHorizontal` / `ignored and deleted, <reason>
  (line: ...)` / `none in the ini`. One line per write: `stored u_ref: saved, u1|...` / `deleted from the ini`.
- The Look inputs section's own u_ref line and its dump still show the live median only (the nudge test's value).

## 6. Verified against assumed

**Verified, and how:**

- **The names are stable.** `eIAKBMLookHorizontal = 244` and `eIAKBMLookVertical = 245` are entries of the game's
  input-action enum (`ZHMModSDK/Include/Glacier/Enums.h:8870-8871`). They are the game's action names, not something
  per launch. Only the slot index changes, and everything is keyed on names.
- **The detour sees the names without "Find look inputs".** The detour runs on every `Analog` call whatever we tick;
  "Find" only decided whether we recorded. No other `Analog` detour exists in the SDK or the other mods (grep), so
  nothing filters the call before ours.
- **The names are called at value 0.** The 2026-12-16 dump: `eIAKBMLookHorizontal | calls/frame 1.0 | peak 0`.
- **Recording doesn't change the game's value.** The watch path is the Find path: `CallOriginal`, then return that
  same value. It is the path the 2026-12-16 nudge session ran with Find on.
- **Tracking doesn't use u_ref.** From the code (section 4).

**Not verified (the game is needed):**

- Whether the names are called while the SDK panel has focus. If they are, the names are ready while the panel is
  still open. If not, one frame after it closes.
- How large u_ref is in other sessions, at other fps, and with another sensitivity (R4). Only one value is on record.
- How much the passive median (normal play) differs from the deliberate slow sweep (section 11).
- The total number of analog calls per frame, so the detour's per-frame cost is a bound, not a measurement.

## 7. Self-check

- **Null checks:**
  - Detour: `th`, `th->m_szName` (unchanged, before the copy).
  - `FindWatchedSlot`: each `FindReadyName` result is checked before `IsSameName`.
  - `UpdateAimbotURef`: `s_Horizontal` is checked before the deref.
  - `DrawAimbotReadiness`: both names are checked before `m_Chars`.
  - `LoadStoredURef`: no pointers. A `std::string` copy of the setting, and a NUL-terminated copy of the name for
    `CopyActionName`.
- **Loops bounded:**
  - `ParseStoredURef`: at most 4 fields, then "too many".
  - `FindOrClaimLookSlot`: 64 slots, and only until the slot is cached.
  - `CopyActionName`: 47 bytes.
  - No new per-frame loops.
- **No pointers kept across frames:**
  - `StoredURef` holds values: a float, an `ActionName` array, string literals.
  - The cached default slots are indices, and a ready slot's name never changes.
- **No allocation in the detour or per-frame code:**
  - The detour copies onto the stack.
  - `UpdateAimbotURef` and `QueueURefSave` use only values and compares.
  - `FlushURefFile` allocates (`std::format`, `ZString`), but only when a write is queued.
  - `LoadStoredURef` runs once.
  - The new status lines are render-thread ImGui text, like the gain lines next to them.
  - The status copy grows by one `StoredURef` (about 90 bytes, a memcpy).
- **File written only on a changed accepted value, never per frame:**
  - `m_StoredURef.m_FileOp` is set only by `QueueURefSave` (at most once a minute, and only when the value is more than
    5% off the last written one) and by `DropStoredURef`.
  - It is cleared by the flush, which runs at most once per frame, with no press and no gain write.
- **Thread use:**
  - `m_StoredURef` is game thread only after `OnEngineInitialized`, where it is loaded before the frame update is
    registered.
  - The render thread reads atomics (`m_AimbotURef`, `m_AimbotURefSource`, `m_URefSamplesUsed`) and the status copy,
    under `m_AimbotMutex`.
  - The detour reads atomics and ready slots only.
- **No writes to game memory, no new hooks, no new game calls.**
- **Imports unchanged.**
- **Every existing stop is untouched.** No threshold changed. The only stop-adjacent change is the extra
  `DropStoredURef` before the existing "not consumed" stop.
- **Panic key and focus are unchanged:** End unticks Aimbot, which ends the watch path too. `UpdateAimbot` still never
  starts a press with focus, and `FindLookDelta` still sends nothing with focus.
- **Files touched** (`git diff gaincache --stat`): `Mods/AimAssist/Src/AimAssist.cpp`,
  `Mods/AimAssist/Src/AimAssist.h`.

## 8. Deviations

1. **A sibling key `[gain] uref`, not an extension of the gain line.** The gain line is deleted on every gain drop
   (section 2). The gain's format and tag stay `v1`, untouched.
2. **The prompt's "u_ref caps injected input and the lock loop" doesn't hold for the aimbot** (section 4). The guard
   is therefore on the pulses only.
3. **The two default look names claim a slot at value 0,** in the watch path only. Without that, "relaunch, tick,
   hold right mouse at once" would find no slots and wait for a mouse move.
4. **The nudge test still needs the live u_ref** ("Find look inputs" plus a sideways move, as before). `m_URef` stays
   the live median. The aimbot reads the new `m_AimbotURef`. That keeps the nudge workflow unchanged and its
   closed-loop cap away from a stored value.
5. **Extra drop:** a stored u_ref is deleted when a pulse sized from it isn't consumed. It is cheap, and a value that
   can't calibrate shouldn't come back next launch. Cost: if the camera ignored the input for another reason, the
   next press waits for 30 sideways frames.
6. **The status bar shows "not ready"** while the box is ticked and idle, so the user sees it with the panel at its
   default size.
7. **Wording:** the Look inputs header text changed, and StartAimbot's two not-ready messages are now plain
   instructions. The camera-problem detail now shows only when the camera is the problem. Before, it also showed
   behind a "pick both look names" stop when the pose was missing.

## 9. Untested

- Everything in the game (R1 to R8).
- That both names appear one frame after ticking, with or without the panel open.
- How the passive median compares with a slow sweep, and how u_ref moves with fps and sensitivity.
- The fps cost with the box ticked.
- What the ini looks like after a gain write and a u_ref write in the same session. Both go through the same
  `ModSettings` map, and the harness round trip kept both keys.

## 10. Known limits

- If "Find look inputs" fills all 64 slots before the default names appear, the watch path can't claim them. That
  needs Find on with 64 different moving names; the 2026-12-16 session used 6.
- A u_ref measured above 120 (very low fps, high DPI) works for that launch but isn't stored. Such a user needs the
  sideways move each launch, and the readout says `not saved: u_ref not finite or out of range`.

## 11. Least sure

**The passive median is probably larger than the deliberate slow sweep's, so the first-ever calibration twitch gets
bigger.**

- Before, u_ref came from a slow left-right sweep with "Find look inputs" on.
- Now it also comes from normal play while the box is ticked: turning to look at things, faster than a sweep.
- The "horizontal dominates" rule and the 128-frame median only cut off flicks. Normal turning still pushes the
  median up.
- From the model:
  - a median 2x the sweep value makes the first press's twitch 3.9 / 5.8 / 7.7 deg per axis instead of 2.9 / 3.9 /
    4.8 (L = 1 / 2 / 3);
  - 4x makes it 3.9 / 7.7 / 11.6.
- This applies to every calibrating press on a live u_ref. Those presses aren't halved. The halving is only for a
  stored u_ref no live median has confirmed.
- The prompt says to keep the existing sampling rules, so I flag it instead of changing it.
- R1 and R7 show the number (compare it with the 2026-12-16 value of 30).
- If it is well above 30, the cheap fix is a fixed pulse fraction of the median for passive samples, or a lower
  percentile. That is a sampling change for Agent 0 to decide.

## 12. In-game test script: aimbot ready (build at `eca0163d`)

Offline, single-player, Hitman 1 missions: Paris, then Sapienza. Stand somewhere quiet with NPCs 10 to 20 m away.

### Install (Agent 0 runs this on the user's word; nothing here has been done)

Game folder: `C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail`. Close the game first.

1. Back up `Retail\mods\AimAssist.dll` → `Retail\AimAssist.dll.bak-preready`.
2. Copy `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone\_build\x64-Release\Mods\AimAssist\AimAssist.dll`
   → `Retail\mods\AimAssist.dll`.
3. `ZHMModSDK.dll` and `mods.ini` stay as they are.

**Rollback:** copy `AimAssist.dll.bak-preready` back. The older builds ignore the `uref` line, so it can stay.

### How to edit `aimassist.ini`

- The game must be closed.
- Open `Retail\mods\aimassist.ini` in Notepad. Under `[gain]` there may be two lines:
  - `stored = v1|...`: the gain;
  - `uref = u1|6B128685|<number>|eIAKBMLookHorizontal`: u_ref.
- Leave `[ui]` alone. Save.

### R1. Fresh state, first run ever: the one-time setup

1. Delete both `stored = ...` and `uref = ...` lines (and the `[gain]` line if nothing is left under it).
2. Launch the game. The loader log (`HITMAN 3\ZHMModLoader.log`) has:
   - `[AimAssist] stored gain: none in the ini ...`
   - `[AimAssist] stored u_ref: none in the ini ...`
3. Load Paris. Press Insert, open the Aimbot tab. Do **not** open Advanced and do **not** tick "Find look inputs".
4. The Aimbot box is **not greyed out**. Before ticking, the line under it reads `Tick it, close the panel (Insert)
   and hold right mouse. The first time ever, ...`.
5. Tick Aimbot and read the line under it. Expect `Not ready: close the panel, move the mouse sideways a little, then
   hold right mouse (u_ref: 0 of 30 sideways frames).` It may say `(look names not seen yet)` instead, if the game
   doesn't read look input while the panel is open. Note which one.
6. Press Insert to close the panel. Move the mouse slowly left and right for about 2 seconds, mostly sideways.
7. Press Insert again. Expect `Ready: look names eIAKBMLookHorizontal / eIAKBMLookVertical, u_ref <N> (measured live,
   <M> frames).` **Write down N.**
8. Open Advanced, scroll to the status block. Expect `Stored u_ref (mods\AimAssist.ini): the live median (saved);
   value <S> for eIAKBMLookHorizontal`. The loader log has `[AimAssist] stored u_ref: saved, u1|6B128685|<S>|...`.
   S is saved at the 30th sideways frame, so it may differ a little from N (the median keeps updating). Within a minute
   nothing rewrites it. After that it is rewritten only if N moves more than 5% away from S.
9. Close the panel. Face an NPC with the head near the crosshair, hands off the mouse, and hold right mouse.
   - Expect the usual short calibration twitch, then the lock.
   - Under Advanced: `Gain used ... (measured this press)` and `u_ref this press: N (measured live)`.
10. Let go. The gain is saved as before (`stored gain: saved` in the log).

### R2. Relaunch: tick and go

1. Quit the game fully and launch again. The log has `stored u_ref: loaded, N for eIAKBMLookHorizontal` and
   `stored gain: loaded, ...`.
2. Load Paris. **Before** opening the panel, turn to face an NPC (head near the crosshair).
3. Insert, tick Aimbot, Insert to close. **Without moving the mouse**, hold right mouse at once.
4. Expect it to lock onto the head with **no twitch**. There should be no "Find look inputs" step and no greyed box.
5. Open the panel. The line under the box reads `Ready: ..., u_ref N (stored; the live value takes over at 30 sideways
   frames, <k> so far).`
6. Advanced shows `u_ref this press: N (stored, calibration pulses halved)`. With a stored gain the press doesn't
   calibrate, so the halving has no visible effect here.
7. Play normally for a minute, then open the panel. Expect `Ready ... (measured live, <M> frames)`. The u_ref now
   comes from normal play. **Write down this number too** (it answers section 11).

### R3. Another mission

1. Exit to the menu, load Sapienza. Tick state and names stay within a launch. Face an NPC, hold right mouse: it locks,
   no twitch.
2. Quit, relaunch, go straight to Sapienza and repeat R2 steps 2 to 4. Same result expected.

### R4. In-game mouse sensitivity

1. Note the u_ref under the box (R2 step 7's number).
2. Options: move mouse sensitivity (and aim sensitivity) a long way, for example from the middle to near the top.
   Note the before and after values.
3. Back in the mission, close the panel, move the mouse slowly sideways for 2 seconds, and open the panel. Read
   u_ref.
   - **About the same:** the game applies sensitivity after our hook. u_ref doesn't depend on it.
   - **Clearly bigger or smaller:** sensitivity scales the value we see. The stored u_ref is stale after a sensitivity
     change until 30 sideways frames come in (seconds of normal play). A stale press uses halved pulses.
4. Hold right mouse on an NPC and note what happens (the gain-persist G5 outcomes apply).
5. Put the sensitivity back afterwards.

### R5. Deliberately wrong stored u_ref

Each part starts with the game closed and the ini open in Notepad.

**R5a: too big, within bounds (tests the guard).**

1. Delete the `stored = ...` line (the gain), so the press has to calibrate.
2. In the `uref` line, replace the number between the second and third `|` with `120`. If your N from R1 is above
   30, use 4 x N, but not more than 120.
3. Launch, load Paris, and face an NPC before opening the panel. Tick Aimbot, close the panel, and **don't touch the
   mouse** (a mouse move would let the live value replace the stored one).
4. Hold right mouse. Expect a calibration twitch **bigger than R1's** (model: about 4 to 8 deg each way instead of
   about 3 to 5), then the lock.
5. Advanced: `u_ref this press: 120 (stored, calibration pulses halved)`.
6. Then move the mouse sideways for 2 seconds. `u_ref now` switches to `measured live`, and the log shows
   `stored u_ref: saved, u1|...|<N-ish>|...`. The 120 is gone from the file. Check it after quitting.

**R5b: out of range.**

1. Set the number to `500`.
2. Launch. The log says `stored u_ref: ignored and deleted, u_ref not finite or out of range (0.5 to 120) (line:
   ...)`.
3. Advanced: `Stored u_ref ...: ignored and deleted at startup: ...`.
4. Ticking Aimbot shows `Not ready ... (u_ref: 0 of 30 ...)` until you move the mouse sideways.
5. After quitting, the `uref` line holds the new live value.

**R5c: too small.**

1. Delete the `stored = ...` line again. Set u_ref to `0.5`, the lowest value that loads.
2. Launch, tick, don't move the mouse, and hold right mouse on an NPC.
3. Expect a very small turn and probably `stopped: look input not consumed`. Advanced then shows `Stored u_ref ...:
   deleted: a calibration pulse sized from it didn't turn the camera`. The next press says not ready until you move
   the mouse sideways.

**R5 cleanup.** If any R5 press locked after a calibration, quit and delete the `stored = ...` line once more. That
gain came from an odd pulse and shouldn't be kept. The next press calibrates normally.

### R6. Frame rate, ticked against unticked

1. Same spot, panel open (the status bar at the bottom shows fps), standing still, ESP as you normally have it.
2. Read the fps for about 5 seconds with Aimbot unticked, then for 5 seconds ticked. Do it twice.
3. Expect no difference beyond the normal wobble.

### R7. Dumps

1. With Aimbot ticked and ready, press "Dump aimbot result to log" (bottom of the basic part). Expect the lines
   `[AimAssist] names eIAKBMLookHorizontal / eIAKBMLookVertical, u_ref N (stored|measured live), ...` and
   `[AimAssist] u_ref now: N (measured live, M live sideways frames); stored u_ref (mods\AimAssist.ini): ...`.
2. Advanced → Look inputs → "Dump look inputs to log" (leave "Find look inputs" unticked). Expect `Find look inputs:
   off` and only `eIAKBMLookHorizontal` and `eIAKBMLookVertical` in the list (`2 of 64 name slots used`). The u_ref
   line there shows the live median.

### R8. Stops still work

1. Hold right mouse on an NPC and press End: the turn stops and Aimbot unticks.
2. With the panel open (focus), hold right mouse: nothing turns.
3. Untick Aimbot: right mouse aims normally.

### What to paste back

- N from R1, and R2 step 7's passive number. Say which one R5 used.
- R1 step 5: which "not ready" text appeared first.
- R4's outcome, with the sensitivity values and the u_ref before and after.
- R5a: how big the twitch felt compared with R1, and the `u_ref this press` line.
- R6: the fps, unticked and ticked.
- The `[AimAssist] stored u_ref:` and `stored gain:` lines from `ZHMModLoader.log`, both dumps from R7, and a "Dump
  aimbot result to log" for any press that stopped unexpectedly.
- The `[gain]` section of `aimassist.ini` at the end.

| You see | Meaning |
|---|---|
| Box greyed out | The aim key binding failed (log: `key bindings ... failed`). Report the log |
| `look names not seen yet` stays after closing the panel and moving the mouse | The detour doesn't see the names without Find. Stop, report: the prompt's stop condition |
| Twitch on R2's first press | The gain wasn't loaded (gain-persist issue), or the names don't match. Check the startup log |
| R5a twitch far bigger than the model's 4 to 8 deg | The guard isn't working as modelled. Report the dump |
| fps drops by more than a few when ticked | The detour's watch path costs more than measured. Report both numbers |
| R2 step 7's u_ref much bigger than R1's N | Section 11: passive sampling inflates u_ref. Report both numbers |

**Pass:**

- R1 is the only setup: tick, sideways move, press.
- R2 and R3 lock at once after a relaunch with only the tick.
- R5a's twitch is bounded and the value is replaced.
- R5b deletes the line, and R5c deletes it after the stop.
- R6 shows no fps change.
- R8 behaves as before.
