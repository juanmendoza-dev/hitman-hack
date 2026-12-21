FIX THEN OK: no crash, stuck-focus or stuck-mouse path found, but a wrong saved gain can survive when its first sign of trouble is a "target left the cone" loss, and then it comes back on every press and every launch (C1).

# Combined review: everything since the aimbot v1 review

Reviewer: Agent 2. Diff `3585b1ee..eca0163d` (worktree `ZHMModSDK-headbone`, branch `ready`). Read-only, nothing built or run.

Files changed: `Mods/AimAssist/Src/AimAssist.cpp/.h`, `BoneRead.cpp/.h`, `SkeletonEsp.cpp/.h`, `Ui.cpp/.h`, `ZHMModSDK/Src/ModSDK.cpp/.h`. Nothing else. The mod's `CMakeLists.txt` did not change: it globs `Src/*.cpp`, so the new files are picked up without editing it.

## Safe to install for the in-game test as-is?

**Yes**, with these conditions:

1. Keep the aimbot FOV at the default 15 deg, or at least 5 deg, for the whole test. C1 needs a narrow cone to happen.
2. Don't hand-edit `AimAssist.ini` before the test. If you want a clean "first launch", delete its `[gain]` section (both `stored` and `uref`) with the game closed.
3. If presses keep ending with "target left the cone" or "3 live targets lost" right after the lock, and that happens every press, close the game and delete the `[gain]` `stored` line. That is C1: the saved gain is wrong and nothing deletes it.
4. After a press that ended in a gain stop ("turned the wrong way", "gain no longer fits", "view shaking", "growth stop"), let go of right mouse and play on for at least one more frame before quitting. The file is updated on the frame after the press (C2).

## Findings

All line numbers are at `eca0163d`.

| ID | Severity | File and line (commit) | Failure scenario | Suggested fix |
|---|---|---|---|---|
| C1 | Medium | `AimAssist.cpp:4690-4699` (cone check), `4427-4446` (LoseTarget), `4126` before `4160`, `4177-4189` (cached lock, no wide cone). Commits 55b38c3b, 762690da, 0c573b2f | A cached or file-loaded gain that is wrong (wrong sign, or 2.3 to 5 times too small: a sensitivity change, a hand-edited file, another camera mode at the same FOV) at a small FOV (2 to about 5 deg). The cone check in `UpdateLockedTarget` runs before `StepTracking`, and a cached press has no wide cone, so the cone is 2x FOV (4 to 10 deg). The wrong turn pushes the target out of the cone a frame or two before the soft start's "wrong way" verdict (ratio -0.5 needs about 3 frames once the turn shows) or the oscillation stop. `LoseTarget` treats it as a lost live target: with auto switch it re-locks up to 3 times, then stops with "3 live targets lost". Without auto switch it stops with "target left the cone". Neither path calls `DropCachedGain`. The bad gain stays in the cache and in `AimAssist.ini`, so every press and every launch does the same few degrees of wrong turn. Motion stays bounded (cone, total turn cap, 1 deg/frame soft start cap). | In `LoseTarget`, when `p_StillAlive` and the press is still unverified (`!m_Verified`, the soft start hasn't confirmed the gain yet), stop and call `DropCachedGain("dropped: target lost before the gain was confirmed")` instead of waiting or re-locking. Or give cached presses the same wide cone as calibration until the soft start verifies. |
| C2 | Low | `AimAssist.cpp:3970-3975` (flush), `2106-2112` (destructor). Commits 0c573b2f, e1cff424 | A pending file write (save or delete) only happens on a later play-mode frame with no press running. If the game is quit or the mod unloaded before that frame, the write is lost. A lost delete means a gain that a stop rejected is loaded again next launch. It is usually rejected again by the same stop, except in the C1 case. Unlikely: the next frame after release normally comes. | Flush a pending `m_GainFileOp` / `m_StoredURef.m_FileOp` in `~AimAssist` (the settings calls are mutex-protected in `ModSettings`, so any thread is fine). |
| C3 | Low | `AimAssist.cpp:4195-4201`, `4733-4738`, bounds `160-161`. Commit 12b30346 | A stored u_ref is dropped only if a pulse sized from it isn't consumed. One that is too large (for example measured at 40 fps and used at 165 fps, or a hand-edited 120) is never dropped. Each press without a cached gain then sends pulses up to 2 times normal size. The 6-frame cap and the 2 deg stop bound it (about 8 to 15 deg diagonal at the recorded gain, more at a higher in-game sensitivity), so the report's bound holds. At FOV 2 to 5 deg that swing can push the target out of the calibration cone (FOV + 10). The press then stops on the cone, the u_ref is kept, and the next press does it again until the live median has 30 frames. Once a gain is cached, pulses stop, so this only affects the first presses. | Also drop the stored u_ref when the pulse stop fires on the first pulse frame it can see (turn of 2 deg or more within lag + 1 frames), or when a calibrating press with a stored u_ref ends on a cone loss. |
| C4 | Low, pre-existing | `AimAssist.cpp:2276`; SDK `ImGuiRenderer.cpp:839-848`, `1339-1346` | Press Insert (panel open), then F11. The SDK clears focus and hides the UI, but with the UI hidden it never calls `Draw`, so our `OnDrawUI` isn't called and `m_UiHasFocus` stays true. The game gets its input back, but the aimbot does nothing on right mouse until F11 and Insert are pressed again. Safe direction (it can't act), but it will look like "aimbot broken" during the test. Same in the v1 code. | In `OnFrameUpdate`, also treat focus as off if `OnDrawUI` hasn't run for over 200 ms (a render-thread time stamp). Or tell the tester: don't press F11 while the panel is open. |
| C5 | Low | `AimAssist.cpp:2174-2179`. Merge b9167162 | With F11 hiding the drawing, the box ESP's actor pass and up to 32 skeleton reads a frame keep running on the game thread for nothing (`OnDraw3D` doesn't run, so nothing is drawn). Cost only, plus raw reads nobody sees. | Skip `CollectActors` and `UpdateSkeletonEsp` when `OnDraw3D` hasn't run in the last 200 ms (render-thread time stamp). |
| C6 | Low | `SkeletonEsp.cpp` step 2 (slots matched by `m_Id`). Merge b9167162 | An NPC is destroyed and a new actor is allocated at the same address within 3 frames. The new actor gets the old NPC's held model pose on its own matrix for up to 3 frames, a wrong-looking figure. Plain data, no memory read, no crash. Cleared on a scene change (`UpdateSkeletonEsp`, `p_SceneCleared`). | Optional: drop a slot's held pose when the actor's foot moved more than 2 m since its last good read (as the aimbot does). |
| C7 | Low | `ModSDK.cpp:1024-1028`; SDK `UI/ModSelector.cpp:36-48`. Commit 39d2d7a8 | With `hide_sdk_menus=true` and no active mods (fresh install, or mods.ini reset), the mod selector that normally opens by itself is never drawn, and the menu bar that opens it is hidden. There's no in-game way to enable a mod. Focus can't get stuck: the skipped Draws only request focus, they never hold it. A bad value (`yes`, `TRUE`) reads as false, so the menus show: safe. | Draw `m_UIModSelector` even when hidden if it has `m_ShouldShow`, or ignore `hide_sdk_menus` when no mod is active. |
| C8 | Low (nit) | `AimAssist.cpp:2713-2731`. Commit 6939b64f | With Aimbot ticked, every call for the two look names now calls the original itself and returns `HookAction::Return` with the same value. In the SDK's hook chain, Return skips any later detour on `ZInputAction::Analog`. No other mod in this tree detours `Analog` (FreeCam only calls it), so the claim "ticking changes no game behaviour" holds with today's mods. A future mod hooking `Analog` could break. | None needed now. If that ever matters, return `Continue` when there is no delta. |

Not findings, but worth knowing:

- **SEH faults (BoneRead).** A page freed between `CheckPages` and the `memcpy` still faults. Within one call the page cache means pages aren't checked again (and in the skeleton's reuse path, not again within the frame). Every such fault is inside `__try` (`ReadGuarded`, `ReadSkeletonGuarded`) and becomes `Fault`. No vectored exception handler is registered anywhere in the SDK or mods, so nothing sees it first. Likelihood is low: actors are destroyed on the game thread, between our frame updates, and the pose array only moves on a rig swap.
- **Opt-in actor-type line (A7).** `IsReadable` uses `VirtualQuery` outside the bone reader's once-a-frame budget. Pre-existing, opt-in, window-open only.

## Exit checklist (item 3)

"Clears the output" means `ClearLookOutput` (`3785-3790`: replace flag off, both deltas to sequence 0, stamp to 0) runs on that frame, so the detour returns the user's own value on the next call.

| Exit | Result | Where |
|---|---|---|
| Target killed | clears the output | `4644-4646` → `LoseTarget`: `ClearLookOutput` `4448`, or `StopAimbot` `4434/4439/4444` → `5015` |
| Target vanished (left actor list) | clears the output | `4639-4641`, same path |
| Target moved over 2 m in a frame (teleport) | clears the output | `4651-4653`, same path |
| Out of range | clears the output | `4676-4678` |
| Too close / between camera and 47 | clears the output | `4681-4687` |
| Left the cone | clears the output | `4694-4699` (but see C1: the gain isn't dropped) |
| Right mouse released | clears the output | `FindStopReason` `1508-1510` → `StopAimbot` `3946`; detour also gates on `m_AimKeyState` `2776` |
| Toggle off | clears the output | `1491-1493` → `3946`; detour gates on `IsLookOwnerEnabled` `2776` |
| Panic key (End) | clears the output | `HandlePanicKey` `3165-3166`, runs before `UpdateAimbot` (`2165` before `2168`) |
| UI focus | clears the output | `1503-1506` → `3946`; detour gates on `m_UiHasFocus` `2777` the next render frame (C4 for F11) |
| Pause, menu, loading | clears the output | frame gap over 100 ms `2197-2203` → `1499-1501` → `3946`; until then the detour drops any publish older than 50 ms `2781-2785` |
| Scene clear | clears the output | `OnClearScene` `2822-2824` clears at once; the press stops next frame `1495-1497` |
| No player | clears the output | `4093-4095` |
| Camera not usable | clears the output | `4086-4088` |
| Toggle (or release, focus, End) during the retarget delay | clears the output | `Waiting` counts as active (`690-693`), so the stop check at `3942-3946` runs. The output was already cleared by `LoseTarget` `4448` |
| Safety stops: camera far `4486`, camera jumped `4515/4526`, total turn `4148`, aim-in FOV `4562`, wrong way `4615`, not consumed `4740/4817`, gain off `4822`, growth `4860`, shake `4874`, target at camera `4710` | clears the output | all `StopAimbot` → `5015` |
| Per-press caps: 10 targets, 3 live lost | clears the output | `4438-4445` |
| No target at the press | clears the output | `4239` (auto switch off). With auto switch on it waits, and nothing was published yet |

Hard lock and auto switch: the replace flag is only set by a publish (`3765`) and every path above clears it, so the user's mouse can't stay replaced after a stop or into `Waiting`. A new press publishes with a new sequence number (`3763`), and a cleared axis has sequence 0, which `TakeLookOutput` (`482-494`) turns into 0. No delta from one press reaches the next. NaN or infinity never reaches the game: the replace path sends 0 for a non-finite value (`2740`), the add path returns the user's value (`2759-2761`).

## What I checked and found fine

**1. Bone reads (BoneRead.cpp).**

- Every pointer in the chain is null-checked and page-checked before its block is copied: actor+0x90, entity (iface - 0x88, underflow checked), network, bone data, X+0x10C, pose, parents, map buckets and nodes. Vtables are checked on entity, iface, network and bone data. All maths runs on local copies.
- Bone count must be 20 to 400 and equal the array size. The parent table must be at least n long. The map count, bucket count and node index are capped, and a chain is at most 64 steps. The parent walk is capped at n steps, so a cycle ends as `BadBone`.
- `CheckPages` rejects overflow, non-user addresses and sizes over 64 KB, and handles at most 17 pages per call.
- `VirtualQuery` gets one call a frame: `BeginFrame` runs once per `OnFrameUpdate` in `UpdateAimbot` (`3923`), before the skeleton pass. The aimbot and the skeleton ESP share that budget.
- Busy flag, chain re-read and `CheckStillWhole` for heads. A whole-pose re-read for skeletons. A reused pose that reads torn gets one fresh read.
- `0x10FD0B0` is never called (only a comment mentions it).
- The sanity bounds reject garbage (non-unit quaternions, non-finite values, a torso outside 0.40 to 0.90 m, a head outside the box around the foot). Nothing remembers a failure per NPC, so no NPC can get stuck as "failed": a failed read only falls back to foot + height that frame.
- The world matrix is always passed as a copy (`ActorSample`, `TargetRead`, `SkeletonActor`).

**2. Skeleton ESP.**

- Fixed arrays, no allocation, no string formatting per frame.
- 0 actors: empty sorts, no camera read. 64 figures and 32 reads a frame are within the arrays.
- A held pose is at most 3 frames old and is placed with plain maths on this frame's matrix. Poses are cleared on a scene change and when the ESP is off. The render thread copies the frame under the mutex and drops frames older than 200 ms.
- The range slider is clamped to 5 to 100 m, and the ESP distance to 10 to 200 m.

**3. Input path.**

- Lead: velocity filtered and clamped to 10 m/s, and reset on a jump. `dt` is capped at 1/30 s. `dt` of 0 gives a speed cap of 0. A non-finite lead becomes 0. A hitch over 100 ms stops the press.
- Total turn is reset per target at each pick (`4253`), but the cap of 10 targets a press bounds a chain of re-locks, and each new target must be inside the FOV cone when it is picked.
- The 3-frame re-lock hold only turns off the camera-jump check and restarts the soft start's measurement. The 1 deg/frame soft start cap stays on during the hold, so it can't hide a wrong gain for more than 3 frames.
- Soft start: a gain 5 or more times too small trips the camera-jump check. A gain 2.3 to 5 times off trips the shake stop, or the progress check once the aim-in is over. A wrong sign trips the wrong-way check. All of those drop the gain, except in the C1 case.

**4. Stored gain and u_ref.**

- Empty line: ignored.
- Wrong version tag, too many or too few fields, a number that doesn't parse (`from_chars` must use the whole field), `nan`/`inf`/0/negative-too-small/huge (`|gain|` 1e-4 to 1, FOV 1 to 170, u_ref 0.5 to 120), another PE timestamp, or a name with anything but `[A-Za-z0-9_]`: rejected and the key deleted at startup, no crash.
- A file cut off by a crash either fails the field count, or leaves a cut name that never matches (unused, harmless).
- Names that don't match are ignored, and the next measurement overwrites them.
- A loaded gain goes through every stop a cached gain does. Each of those stops calls `DropCachedGain`, which queues the delete.
- Writes happen only on an accepted measurement or a drop, never during a press, and at most one per frame. u_ref writes come at most once a minute and only on a 5% change.
- The settings calls take the `ModSettings` mutex, so the game-thread writes and the render-thread UI writes can't clash.
- Settings errors are handled: the SDK catches `stod`/`stoll` exceptions, and the UI clamps every loaded value (`ClampFinite`, tab clamp).
- The halved pulse: a pulse turning the other way also hits the 2 deg stop (`fabs`), one that doesn't turn at all ends as "not consumed" and drops the stored u_ref, and at most 6 pulse frames are sent per axis whatever happens.

**5. Detour while ticked.**

- The early return is intact when everything is off (`2698-2700`).
- No allocation, no ImGui, no game call except the original.
- Slots are claimed with a compare-exchange (Empty → Writing → Ready, with release). A name is read only after an acquire load sees Ready, and slots are never cleared. A full table returns -1 and sets a flag. A slot being written makes that call return -1 instead of taking a second slot.
- The value only changes for the two chosen names, only while the output is live (`FindLookDelta`).

**6. UI and SDK patch.**

- The three skipped Draws only draw and request focus. Focus keys are handled in the SDK's WndProc, unchanged.
- Every `Begin` has its `End`, `BeginChild` its `EndChild`, 13 `PushStyleColor` match `PopStyleColor(13)`, and fonts and text wrap are paired.
- `snprintf` is always given `sizeof`.
- The closed window returns before any ImGui call.
- The aimbot never acts with focus on: it is checked at the press (`3952`), every frame (`3942`) and in the detour (`2777`).
- Nothing the aimbot or ESP needs was refreshed only by a removed window. The aim key is read whenever Aimbot is ticked, and the render FOV in `OnDraw3D`.

**8. Ground rules.**

- The only new game call in the diff is `ZInputAction::Digital` on our own shoot-action object (review A2, read-only).
- No new hook. The detours are still `Analog` and `ClearScene`.
- No write to game memory, nothing online, no network.
- The file writes are the SDK settings calls only, to the mod's own `AimAssist.ini`.

## Regression of earlier findings (item 7)

- **A1** (shake from a too-small gain): holds. The shake stop is at `4866-4879`, the first window is 10 frames, the upper bound is min(2.5, 0.9/k) at `4808`, and the FOV check moved to the end of the aim-in (`4559-4567`).
- **A2** (recoil): holds. Recoil grace applies to the camera jump (`4524`), the turned-away and shake counts (`4845`, `4867`), the progress windows (`4811`), and the cache (`4762`).
- **A3** (hand on the mouse): holds. User input is summed in the detour (`2752-2757`). Under the hard lock it is only counted as ignored (`2738`), which is correct, since it never reaches the game.
- **A4** (small FOV fails calibration): holds for calibration (wide cone `4691-4705`). Cached presses don't get the wide cone, which is the root of C1.
- **A5** (delta lifetime): holds. Each delta is taken once per publish (`482-494`), with the 50 ms cap (`2781-2785`).
- **A6** (settle): holds for measured presses (`4112-4116`). Cached presses skip it by design and watch the aim-in instead (`StepAimIn`).
- **A7** (actor-type line): not re-read in depth. It is still opt-in, window-open only, and still uses `IsReadable`.
- **Box ESP F1/F3/F5:** hold. The cap counts boxes drawn (`2332-2335`), frames are dropped after 200 ms, and the max distance is checked finite (`2252-2256`).
- **Nudge F4** (long names): holds (`2709`).
- **Nudge F1** (u_ref bound): now bounded for the stored value (0.5 to 120). The live median is still unbounded, as before.

## Not reached, or only partly

All eight items were reached. Partly covered:

- `StepProgressWindow`, `CollectActors`, `ReadActorType` and the full aimbot UI panels were not re-read line by line.
- The off-game harness in `tools/headbone/` was not run.
- The ring-vs-cone timing in C1 is reasoned from the code and the lag numbers in the reports, not modelled.
