> **Moved 2026-12-26.** Mod source, build and pushes are in this repo now. `PROJECT.md`, "Where the code lives",
> overrides every SDK clone path, branch, worktree and `mine` remote named below. The recorder was rebuilt
> from the new layout, and again after the review: `Recorder.dll` SHA-256 is now
> `a45d814d5656bf939e1381175c31f19bb6099bba4be5d5401c11f0dc62ff340b`.

# Game recorder: implementation notes

Task: `docs/handoff-prompts/agent-1-lab-record.md`. SDK branch `record`, off `ff79c34d` (the commit that is installed now).

## Summary

- **What it is:** a separate small mod, `Recorder.dll`. It writes down what happens in the game, so the lab can play it back later.
- **How to use it:** F5 starts and stops. F6, F7 and F8 say "this NPC is visible", "hidden", "partly visible".
- **It only reads.** It changes no input and writes no game memory. It asks the game one new kind of question: "does a line from
  the camera to this joint hit something?"
- **It is off until F5.**
- **Tested:** in a made-up level in the lab, with the real DLL. 147 checks, 50 planted bugs, all noticed.
- **Not tested:** the real game. Nothing is installed. The line question is worked out from the game's code and has never been run there.
- **Next:** Agent 2 has reviewed it. Agent 0 installs, then a 20-second test clip, then the session of about 8 minutes with the script below.

## Review fixes (2026-12-26)

For the findings in `lab-record.md`. **The DLL changed, but only the message after a mark.** When the game is read, the rays, the mouse detour and the
file format are the same as before, so Agent 2 doesn't need to look again. Files made with the reviewed DLL (`9ea8cfd6...`) still read.

**1. Missing mouse: fixed in the reader.** Each of these is a `PROBLEM` now. The first three are checked for left-right and up-down separately:
- playing frames in which the game never read the mouse, with how many of how many;
- playing frames with more than one read;
- an axis that was read but stayed 0;
- a NaN in the mouse input;
- fewer than 60 frames with left-right movement. That can't be compared with the camera, so it no longer counts as good.

The reviewer's file (mouse values and read counts set to 0) is a test now and ends with exit code 1.

**2. Wrong person marked: fixed in the reader and in the game.** The reader has a `PROBLEM` for every mark over 3 degrees off the crosshair.
The message in the game shows the angle, and over 3 degrees it adds `FAR OFF, mark again`. **The 3 is an estimate.** It is measured
to the head, chest or pelvis, whichever is closest. The mark is still saved, so it can be judged later. The nearest NPC within 10 degrees still gets it.

**3. Old hash: fixed** in install step 2 and in the note at the top.

**4. Restart and level load: both assumptions hold in the exe's code, so the recorder's rule stays as it is.** Read in 3.300.1.0, not run in the game.

| Question | What the code shows |
|---|---|
| Which thread runs `ClearScene`? | The one that runs the play-mode update. The game's frame function (`0x44130`) first does the scene step (`0x49480`, called at `0x4414F`), and that is what calls `ClearScene`. Later in the same function, at `0x45088`, it runs the updates. So a clear is over before the next update starts, never in the middle of one |
| Are there other ways in? | I found one more: the shutdown (`0x42CC0`). It runs after the main loop has returned, in the same function (`0x3BC00`) |
| Are 15 updates enough? | They aren't needed. The first thing `ClearScene` does is take the game loop out of "playing" (`0x3197448`: 3 to 2 to 1) and set the loading stage to 1. Only then does it take the level down. Play-mode updates only run in state 3 |
| When do they run again? | The game's start function (`0x94220`) leads out of state 1. The scene step calls it after the new level is loaded. The code has one other way out, a "stop at this frame" feature (`0xF166C0`), but I found nothing that switches it on. Either way the stage says "playing" only later (`0x95B7E`), and the recorder waits for that as well |
| Who else clears the physics scene? | One function, `0x1112810`. The only call to it I found is in `ClearScene` itself |

The 15 updates stay as a spare. Still assumed:
- My search follows the scene object from the two places the game keeps it. A call that gets the object handed over as an argument would be missed.
- `ClearScene` can be skipped if a flag (`+0xF0`) is set. In this build the function behind that flag seems to always return 0.
- The game does at run time what its code says. Nothing here has been run.

If one of these is wrong, a restart can still crash the game. So the restart is now its own short recording at the very end, where a crash costs nothing else.

**9. Marks in a pause or a load: not done.** Writing them needs a new kind of mark and so a new file version. The sign already says `NO MARK`.
Two of its other points are in the session script now: a body can say `no rays`, and the SDK's mod list must not be used.

Findings 5 to 8: not touched.

## What is recorded, every frame

| What | Notes |
|---|---|
| Time | since the start, the game's clock, frame times |
| State | paused, loading stage, level number (goes up when the game clears its level), window in front |
| Camera | position and direction from the game, and separately what the renderer drew last, with FOV and its age |
| 47 | position and direction |
| Mouse | the look values as the game reads them, and how often it read them. Right and left button |
| NPCs | the nearest 48 within 80 m of the camera: number, alive or not, position, direction, head bone. The nearest 24 also have a skeleton. A failed bone read has its reason |
| Rays | 4 NPCs a frame, up to 7 joints each, 3 layers each: 84 at most. Hit or not, distance, the hit thing's layer, and what it was |
| Skipped NPCs | each NPC says `tested`, `not its turn`, `too far`, `no bones` or `rays off`. How many were in range but not recorded is there too |
| Marks | kind, NPC, angle off the crosshair, the runner-up, time of the key |

- A mark's NPC gets rays in the same frame. Next comes the NPC at the crosshair, then whoever waited longest.
- If a frame with a mark is dropped, the mark goes into the next one, still for the NPC of the key press.
- Ray joints: head, chest, pelvis, both hands, both feet. An NPC without a skeleton but with a head bone gets the head only.

## File format, version 1

`Retail\mods\recordings\<date>_<time>.hmrec`. Source of truth: `Mods/Recorder/Src/RecordFormat.h`. Reader: `tools/lab/recording.py`.

- 12 bytes: `HMRECORD` and the version. Then chunks: magic, type, size, number, CRC-32, data.
- First a header chunk (text): game build, settings, names of joints, layers and bone errors, the game's own layer table, struct sizes.
- One chunk per frame. Every frame has a number, a dropped one too, so a drop shows as a gap.
- Last an end chunk with the counts. Without it the file was cut off, and everything before the cut is still good.
- Joints are millimetres from the NPC's root, 16 bits each. Directions are 1/16384.
- Size: the largest possible frame is 6064 bytes, so 5 minutes at 144 fps are at most 263 MB. The limit of 300 MB holds up to about
  164 fps with everything full. Usual frames are smaller.
- Run, not only calculated: 5 minutes at 144 fps with every NPC, ray and thing slot in use came to 224 MB. 8 minutes came to 352 MB, nothing dropped, and
  `recording.py` read it in 38 s with 421 MB of memory. These were made-up frames.
- Writing happens on its own thread, from a 16 MB buffer made at the first F5. If the disk is too slow, frames are dropped, counted and
  shown. The game never waits for the disk.

`python -I tools\lab\recording.py <file>` prints a summary and `PROBLEM` lines. It notices cuts, drops, NaNs, teleporting NPCs, joints far
from their body, a layer on which no ray ever hit, rays that never recognise an NPC, rays that contradict the layer table, NPCs marked tested without rays, mouse input that is missing, read twice, stuck at 0 or doesn't match the camera's turns, and marks far off the crosshair.
For each mark it says how many joints each layer reached. That table will answer which layer means "seen".

## Raycast findings

SEEN: read in the code of the 3.300.1.0 exe or the SDK. GUESS: likely, not proven. None of it has been run in the game.

| Finding | |
|---|---|
| `ZCollisionManager`: vtable at RVA `0x1F55810`. `RayCastClosestHit` is slot 20, `0x10FB100`, as in the SDK header | SEEN |
| The game calls slot 20 on this object from about 70 places | SEEN |
| `GetCollisionFilter` in the SDK header is wrong: slot 30 is another function with many arguments. The right one is slot 33 and returns the layer number, so the filter **is** the `ERayLayer` number. Not called | SEEN |
| The game also reads the byte at 0x52 of the input, padding in the SDK's struct. The recorder zeroes all of it | SEEN |
| The has-hit flag is at 0x2E. The SDK's `m_bHasHit` is one byte before it. The recorder uses the return value | SEEN, the SDK offset is counted by hand |
| Hit distance is `T` (0x20) times the ray's length | SEEN |
| The hit's collidable layer (0x58) and entity (0x30) are filled in on the simple path the recorder uses | SEEN |
| The output holds counted references. The game releases them at the start of the next call, even for a ray of length 0. The SDK's destructor would leak one per hit | SEEN |
| So: one output, never destroyed, and a ray of length 0 after each frame's last ray | SEEN for the code, not run |
| The query is wrapped in two calls that look like PhysX's read lock | GUESS |
| Safe from the play-mode update: FreeCam, a published mod, casts from there | GUESS |

**Layers.** The table of what each ray layer hits was worked out from the game's setup code. The live table goes into every recording, so it checks itself.

| Layer | Stops at | Doesn't stop at |
|---|---|---|
| 13 `ACTOR_VISIBILITY` | walls, dynamic objects, stairs, invisible "AI vision blockers" (bushes, probably) | glass, NPCs, 47 |
| 5 `ACTOR_LINE_OF_FIRE` | walls, dynamic objects, items, weapons, shot-only collision | glass, NPCs, AI vision blockers |
| 3 `HERO_FIRE` | most things, glass and NPC bodies too | 47's own body, AI vision blockers |

- "A wall blocks the view" is most likely layer 13. GUESS until marks from the game say so.
- Layers 13 and 5 can't hit the target NPC or 47, so any hit is something in between. SEEN in the table.
- Layer 3 normally ends at the target's own body. That is recorded as "the NPC itself".
- The hit entity is matched with the NPCs directly and through up to three logical parents. FreeCam finds NPCs through one parent, but from
  another field (`m_pBlockingSpatialEntity`), so this is a GUESS. If it is wrong, layer 3 says "something else" instead. Layers 13 and 5 don't depend on it.

**Checks before the first ray:** game build, the object's vtable address and the address in slot 20. If one is wrong, no ray is cast, and the sign, the
header and every NPC say so. The ray call has no crash guard on purpose: catching a crash inside it could leave the physics lock held.

## The other "not checked" points

- **Two mods on the mouse input.** Detours run in the order of `mods.ini`. When one returns a value, the later ones don't run (SEEN). AimAssist returns
  one while its aimbot is ticked. So `[recorder]` goes above `[aimassist]`. The recorder never returns a value.
- **Asking the game for the mouse value twice** is harmless. The function only looks up the last input poll and stores which device it used, the same
  both times (SEEN).
- **Why a detour and not a read once a frame:** the detour is proven in the game (nudge test log). A separate read isn't.
- **Free keys.** The key names in the exe include F1, F3 and F4. FreeCam uses F9, the SDK F11, AimAssist End. F5 to F8 weren't found. GUESS: keys the
  user has changed in the game's options, or other programs, aren't covered.
- **NPC numbers** use the address, the game's own actor number (offset `0x119C`, used in 185 places in the exe) and the level number.

## Game calls and hooks

| | Thread |
|---|---|
| Detour on `ZInputAction_Analog`: calls the original for the two look names, then lets the call go on | the caller's |
| Detour on `ZEntitySceneContext_ClearScene`: sets a flag and counts | the caller's |
| Two frame updates, play mode and always. Added at engine start, removed on unload | game |
| `GetCurrentCamera`, `GetLocalPlayer` (SDK), `IsAlive`, type registry lookup: as AimAssist does | game |
| `RayCastClosestHit` | game |
| `DrawText2D`, `WorldToScreen` (SDK) | render |
| Windows: `GetAsyncKeyState`, foreground window, window size | game, render |

## Self-check

- **Null checks:** camera, player, player's spatial entity, NPC list, type registry and type, each NPC's entry, spatial entity, scene context, clock, render
  device, collision manager (every frame, it goes null at shutdown). Camera, player and collision manager each have a planted bug that removes the check. The rest is by reading.
- **Loop bounds:** the NPC count is compared with the list's fixed size (500) first. All arrays are fixed. The packer can't write past its buffer.
- **Pointers over frames:** none is followed. Kept as plain numbers: NPC and thing addresses in the number tables, only ever compared. After the level is
  cleared nothing is read until the scene has played for 15 updates in a row. The game itself stops the play-mode update before that, see "Review fixes", 4.
- **Memory per frame:** none from the heap on the game thread, checked for the writer (200 frames, counter in `operator new`). The capture code uses fixed arrays, by reading. The sign's text goes
  through the SDK's `DrawText2D`, which keeps a list, on the render thread. The longer message after a mark still fits its fixed 80 characters.
- **Hit entity:** read inside a guard. A hit that names nonsense becomes "not identified".
- **Files:** SDK side only `Mods/Recorder` and one line in `CMakeLists.txt`. `Mods/AimAssist` is the same as `ff79c34d`.
- **Every import** of `Recorder.dll` is in the installed `ZHMModSDK.dll` (`2eb67b7a...`), so only one file has to be installed.

## Lab

Two new suites. Full run after the review fixes: ALL 41 PASSED on `main` `af5d749`.

| Suite | What | Checks |
|---|---|---|
| `recorder` | the real writer, made-up frames, read back: every number, 120 cuts, a flipped bit, a crash, dropped frames, a failed write, eleven kinds of nonsense, rays that never hit, missing and wrong mouse input, far marks | 79 |
| `recorder-scene` | the real `Recorder.dll` in a made-up level: wall, glass, dead, unreadable, far, marks, pause, level change, a clear without a stage change, missing camera, player and NPC list, unknown ray function, hanging disk, unload | 68 |

The lab takes the recorder from the SDK clone (`--recorder`), since `record` isn't the branch the lab builds the menu from. Without it the two suites are skipped.

Planted bugs after the review fixes: all 50 in the recorder's files caught, ten of them new.

Before that, the full run of `planted.py`, on `cf917c54`, caught 87 of 88. After that three were added, for the
wait after a clear and two new warnings of the reader. Those and four others in the changed files were run on the new code: 7 of 7. The missed one is old: `recoil-torn`, a race between two
threads that the recoil test only sees when they collide. Run alone afterwards it was caught 3 of 3 times. That test wasn't changed here. The lab's own unit tests: 25 passed.

### What the stand-in can't test

- Whether the ray offsets, layers and entity field are the game's. Its ray function was written from the same findings, so a wrong finding is wrong in both.
- Whether casting is safe in the game, and how long 84 rays take. The time per frame is in the recording.
- Whether the "always" update runs in menus and loading screens as its name says, and how the loading stages go.
- Whether F5 to F8 do something in the game.
- How the sign looks.
- A really full disk. A write that fails in the middle is tested, by a lock on the file. "Disk full" is the same path with another message.

## What I'm least sure of (for Agent 2)

1. `RayCaster.h/.cpp`: the output struct, and that a ray of length 0 releases what the last hit left.
2. `Capture::CastRays`: casting from the play-mode update next to the game's physics.
3. `ReadLineage` in `Capture.cpp`: that 0x30 is an entity ref, and the parent walk.
4. `Recorder::OnPlayUpdate` and `OnClearScene`: nothing may be read between the clear and the next level. Reading starts again after 15 updates in a row with
   the stage at "playing", so also when a restart never changes the stage. The review asked about this, see "Review fixes", 4.
5. `Recorder::AddMarksToFrame` and `ForgetKeptMarks`: a mark must reach the file once.
6. The rate of the writer thread: 20 ms between writes. A crash can lose that much.

## Install (Agent 0, after Agent 2 and on the user's word)

Game closed. `R` = `C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\Retail`.

1. Copy `R\mods.ini` to `R\mods.ini.bak-recorder`.
2. Copy `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\_build\x64-Release\Mods\Recorder\Recorder.dll` to `R\mods\Recorder.dll`.
   SHA-256 `a45d814d5656bf939e1381175c31f19bb6099bba4be5d5401c11f0dc62ff340b`. A new build has another one.
   The DLL from before the review fixes (`9ea8cfd6...`) is kept in `C:\Users\superCookie\projects\hitman-aim\recorder-builds\9ea8cfd6`. It is fine for the
   test clip too, it only doesn't show the angle.
3. In `R\mods.ini` add a line `[recorder]` **above** `[aimassist]`. Nothing goes under it. Don't use the SDK's own mod list afterwards: it rewrites the
   file in any order.
4. Leave `ZHMModSDK.dll` and `AimAssist.dll` alone.
5. After the first start, `HITMAN 3\ZHMModLoader.log` should have `[Recorder] ready, off. Game build 6B128685, rays: ok`. If it gives another reason
   after `rays:`, don't record. Tell Agent 1.

**Rollback:** close the game, put `mods.ini.bak-recorder` back, delete `R\mods\Recorder.dll`. Recordings in `R\mods\recordings` can stay or go.

## Recording session (user, about 8 minutes)

**Before:** offline, a mission you know with people, glass and bushes. No Elusive Target. In the AimAssist menu, everything unticked.

**Keys:** F5 start and stop. F6 = I can see this one clearly. F7 = fully hidden. F8 = partly hidden.

**On the screen:** `REC`, the time and the size at the top. The NPC a mark would go to wears a small number, even behind a wall. After a mark, the line below says
which NPC it was and how many degrees off the crosshair. If it says "FAR OFF", "Too close together" or "nobody", just mark again. Only mark someone who wears
the number. A mark pressed in a pause or while loading isn't saved, and it says `NO MARK`.

**While `REC` is on:** no restart, no loading a save, no quitting. Press F5 and wait for `Saved` first. If the mouse feels different after F5, stop.

**For every mark:** crosshair on the head or chest, hold still for a second, press, hold still for another second.

### First, a test clip

1. Press F5. Look around for 20 seconds and walk a little. Press F6 on someone close, in the open, with nothing between you, no glass either. Press F7 on
   someone fully behind a solid wall. Press F5.
2. Stop there if a yellow line shows up (`NO RAYS`, `NO SKELETONS`, `frames dropped`, `STOPPED`), or if the game does something odd when you press F5 to F8. Tell Agent 0.
3. Tell Agent 0 the clip is there. They check it with the list below. Go on when they say it is fine.

**For Agent 0: the clip is good when** `python -I tools\lab\recording.py <file>` shows all of this:

| Line | Good | If not |
|---|---|---|
| `frames` | nearly all `playing`, 0 dropped | the loading stage or the disk |
| `NPCs` | above 0, about as many as were around | the NPC list |
| `head bones`, `skeletons` | most of them read | the bone reader |
| `mouse and camera` | correlation over 0.9 either way (under 0.5 or `too few to compare` is a `PROBLEM`) | the mouse values, or another mod ate them. Too few: a new clip with more turning |
| `rays on 3 HERO_FIRE` | `the NPC itself` above 0 | hits on NPCs aren't recognised, the entity GUESS is wrong |
| `rays on 13 ACTOR_VISIBILITY` | both `nothing` and `something else` above 0, `STATIC` among the hit layers | the ray results |
| both marks | under 3 deg off | the wrong person, or the crosshair was on an arm or a leg. A new clip |
| the `visible` mark | 6 or 7 of 7 on `ACTOR_VISIBILITY` and on `HERO_FIRE` | the ray results, or the wrong NPC was marked |
| the `hidden` mark | 0 or 1 of 7 on `ACTOR_VISIBILITY` | the same |
| `time per frame` | rays under 1000 us on average | the rays cost too much |

`PROBLEM` lines that are fine: `no camera`, `no player`, `no NPC list` and `no projection`, if there are only a few and they are at a load or at the very start.
`the game didn't read the mouse` is fine for a few frames at a pause, a load or a cutscene (GUESS, the game may not ask for the mouse there), never for a large part of them.
A mark that is reported as far off only spoils that mark, not the recording.
With any other `PROBLEM`, or a line that isn't good: no full session. Give Agent 1 the file and the output. The 0.9 and the 1000 us are estimates.

### Then the real one

1. **Start.** Press F5. Turn the mouse slowly left and right for 10 seconds, then up and down.
2. **In the open.** Five different people, near and far. F6 on each.
3. **Behind a wall.** Watch someone walk behind a wall. When they are gone, put the crosshair where they are (Instinct helps) and press F7. Do this five times, with different walls.
4. **Partly covered.** Someone behind a counter, a car or a door frame. F8. Three times.
5. **Glass.** Someone behind a window you can see through. F6. Three times. Once more with your gun up.
6. **Bushes or a fence.** Someone behind a bush, a hedge or a railing. F6, F7 or F8, whatever is true for your eyes. Three times.
7. **Sitting.** Someone on a chair or a bench. F6. Twice.
8. **A crowd.** Go where it is packed. Walk through for 20 seconds. Mark two people you see and one who is covered by others (F8).
9. **Scope.** Aim with a scope at someone far away, zoom in and out. F6. Then someone half behind something. F8.
10. **Fast.** Run past people for 15 seconds and turn the camera quickly. No marks needed.
11. **Dead.** Kill someone. Look at the body, F6. Walk behind a wall, F7. Press once each and go on, whatever the message says: a body on the ground can fail
    the bone check, and then it says `FAR OFF` or `nobody`, and the reader says `no rays`.
12. **Pause.** Open the pause menu for 5 seconds, then go on.
13. **Stop.** Press F5. Wait until the sign says `Saved`. This is the recording that counts.

### Last, the restart, in its own recording

Only after the long one is saved. This is the one step that could crash the game. If it does, nothing else is lost: tell Agent 0.

1. Press F5. Walk for 10 seconds.
2. Restart the mission **without** stopping the recording. When you are back in, walk for 20 seconds and make two marks.
3. Press F5. Wait for `Saved`.

If something goes wrong in the middle, press F5 and say at which step. What was recorded up to there still counts.
