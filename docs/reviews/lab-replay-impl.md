# Lab replay: implementation notes

Task: `docs/handoff-prompts/agent-1-lab-replay.md`. Stage 9, second half, of `docs/specs/test-lab-roadmap.md`.

## Summary

- **The lab can play your recordings into the real mod.** One command: `tools\lab\replay.bat <clip>`. It ends with a short summary of what the mod did.
- **The mod reads what is in the clips.** All three, every frame: 1,757,543 heads and the 431,711 skeletons the mod drew, at most
  0.02 mm off. Reads that failed in the game fail in the replay too, with 24 small exceptions (see "Gaps stay gaps").
- **The aimbot can steer the camera in a replay.** Once locked on, it is within 0.07 degrees of its aim point half the time. That point is 6 cm over
  the recorded head joint.
- **Your mouse explains the camera.** The recorded mouse alone gives the recorded view to within 0.02 degrees over all of clip 1. Where something else moved the
  camera (recoil, cutscenes), the replay says so.
- **`run.bat`: all 47 suites pass,** the 41 old ones and 6 new ones. 2 min 6 s, it was 1 min 42 s.
- **The mod wasn't changed.** Nothing was installed.
- **Two things about the aimbot worth a look,** see "What the replays showed": it sometimes throws away a gain that was right.

## How to run it

| Command | What it does |
|---|---|
| `tools\lab\replay.bat <clip.hmrec>` | The whole clip, 20 to 70 s. The first time it builds the mod, which adds under a minute |
| `tools\lab\replay.bat <clip.hmrec> --from 2600 --to 3400` | Some frames of it |
| `tools\lab\run.bat` | Everything, with five short parts of the clips |
| `tools\lab\run.bat --whole-clips` | Also the three clips from start to end, about a minute more |
| `tools\lab\run.bat --clips <folder>` | Clips from another folder |

Without the clips their suites say SKIP. `replay-made-up` always runs: a small made-up clip, written by the recorder's real writer.
No clip or part of one is in the repo.

## What a replay can't tell

- **NPCs don't react.** They walk where they walked, whatever 47 does. A target that you shot in the recording dies in the replay at that moment, aimed at or not.
- **NPCs are missing.** The recorder keeps the nearest 48. Up to 238 in range weren't recorded in some frames, so timings are not game performance. An NPC that
  leaves those 48 is gone for the mod too. The summary counts that apart: "the NPC left the recording, not the game".
- **47 walks the recorded path,** also when the aimbot turns the camera.
- **Walls don't push the steered camera.** It keeps the recorded distance to 47.
- **Pressing the button in a scripted press doesn't zoom.** Only your own two presses (clip 2) have the real zoom.
- **Heads are read by the mod's bone reader built into the stand-in game,** not by the DLL. What the DLL itself reads is checked through the skeletons, the boxes and the target.
- **It isn't the game.** A green replay doesn't replace the in-game test.

## How close it is

| What | Tolerance | Worst found |
|---|---|---|
| Heads, joints read in that frame, feet, 47, recorded camera position | 0.1 mm | 0.01 mm |
| Poses the mod held for up to 3 frames, against the recorded pose of that many frames before, moved along with the NPC | 0.1 mm | 0.02 mm |
| Recorded camera direction | 0.001 deg | under 0.001 |
| NPC count, who is in range, failed reads, ray results | exact | exact |
| Same clip twice, two separate runs | every byte | the same |

The comparison is in Python and uses `recording.py`, not the C++ code that feeds the clip to the mod.

**Planted mistakes, each one noticed:**

| Mistake | Noticed by |
|---|---|
| NPCs one frame late | heads, joints, NPC positions |
| Two NPCs swapped | heads, joints, NPC positions |
| Camera gain 10% off | the mouse no longer explains the camera |
| Scene clear dropped | an old pose is still drawn, old failures are still counted |

Five bugs planted in the mod itself (wrong bone offset, frozen skeletons, dead NPCs kept, flipped aim, scene clear ignored) turn replay suites red as well.

## The steered camera

**The model.** One mouse unit turns the view by 0.06875 degrees at 40 degrees of zoom, less when zoomed in, in proportion. It shows one frame later. Up and down stop at 45 and -70.

**Does it hold?** The recorded mouse went into the model and the result was compared with the recorded camera:

| Clip | Turned | Off, typical | Off, 95% under | Off, most | Put back |
|---|---|---|---|---|---|
| 1 | 1,995 deg | 0.004 deg | 0.009 | 0.018 | never |
| 2 | 4,667 deg | 0.016 deg | 0.028 | 0.049 | 395 of 21,181 frames |
| 3 | 342 deg | 0.004 deg | 0.047 | 0.050 | 90 of 5,104 frames |

"Put back": something other than the mouse moved the camera, by over 0.02 degrees in one frame or 0.05 added up. The model then starts again from the recorded
camera, so "most" can't go over 0.05 there. **Without the 0.05 limit** the most was 0.28 degrees in clip 2 and 4.95 in clip 3, where a slow camera pan at the start of the mission
added up unnoticed. Jumps over 0.02 in one frame were put back in those runs too. Clip 1 is the same either way. The frames:

- **Clip 2:** 7388-7390, 8599-8600, 8792-8798 (cause not looked into), 20111 and 20159-20257 (aiming and shooting), 21131-21453 (scripted, looks almost straight down).
- **Clip 3:** 652-1210 and 1551. The start of the restarted mission, most likely its intro camera.

**The camera circles around 47.** It hangs on a point 1.7 m over 47's feet, about 4.1 m behind and 0.4 m to the right. The replay takes that distance from the clip in every
frame and turns it along with the view. As a test the distance was taken from 30 frames earlier, so the answer wasn't given away: typically 1 mm off. 95% of the time it was
under 2 cm in clip 1, 54 cm in clip 2 and 80 cm in clip 3. The large ones are where the distance itself changed within those 30 frames. I didn't check each cause.

**When the aimbot steers,** movement that didn't come from the mouse (recoil, scripted) is added on top.

## Gaps stay gaps

- Every NPC in every frame has a label: skeleton recorded, head only, failed for the same reason, failed for another reason. The checks compare it with the clip.
- **24 of 1.7 million NPC frames are replayed a little differently.** In 7 the game's head read failed but its skeleton read worked: both fail in the replay. In 17 the head
  was read but the skeleton read failed: the mod gets a body with only a head, so its skeleton read fails for another reason ("chest ID missing").
- Of 3,854 failed reads, 9 can't be staged with their real reason ("pose torn": the game was writing). They fail as "busy" and are labelled.
- Frames without a camera (pause, loading) are labelled as held. The mod gets no update in them, as in the game.
- **Rays:** 1 in 12 NPC frames was tested. `Clip::RaysAt()` in `tools/lab/clip.h` gives chams the results. It returns nothing for "not tested", so that can't be taken
  for "visible" by accident. There is no rule for visible in the code.

## What the replays showed

Report only, the mod wasn't touched. The first two were found with the camera steered by the model, not in the game.

1. **A right gain is thrown away when you press while swinging the mouse fast.** Clip 1, frame 4731: the mouse was turning the view by about 3 degrees a frame. That
   last bit of turn arrives one frame after the lock. The mod takes it for its own turn going the wrong way, stops, and deletes the stored gain. The next
   press has to measure again. It depends on the game reading the mouse before the mod's update in each frame. The clips fit that, and so does a comment in the mod ("seen 2 frames after it was sent"). The mod already waits 3 frames for this after a re-lock (`c_RelockHoldFrames`), but not at the first lock. 1 of 32 presses in clip 1. The made-up clip shows it too.
2. **The same after "turned away 6 frames in a row".** Clip 2, frame 7362: locked on an NPC 6.5 m away, a steady 0.4 degrees behind, and the gap grew a tiny bit for
   6 frames. The gain was right to 0.1%. 1 of 67 presses.
3. **Your own two presses (clip 2).** At the first, the game zoomed to 30 degrees, at the second to 25. The stored gain is for 25, so at the first press the mod locks on for 0.3 s,
   dead on, then stops ("render FOV differs") and deletes the gain. At the second it measures again, and the target is shot before it is done. The
   recording doesn't say why the zoom differed.

**The 4 NPCs with `implausible offset`** (48, 49, 50 and 51, clip 3):

- They fail in one block, frames 638 to 1553, 916 frames each. That is right after the restart. From 1554 on, 3 frames after a camera cut, all four read normally.
- They stand still, 6 to 12 m from 47, alive. It looks like a mission intro in which their bodies aren't posed yet. The clip doesn't hold the wrong positions, so that is a guess.
- **Does the mod mishandle them? No sign of it.** It draws their boxes in all 3,664 cases and never a skeleton. After the camera cut they are
  behind the camera. From the first frame each one is in view (1739 to 2512) its skeleton is drawn, every time.
- **Not shown:** aiming at them. They were at least 35 degrees from the crosshair. By its code the aimbot would then aim 1.65 m over the feet; `scene-head-read-fails` tests that with a made-up NPC.

## Open questions: marks and rays

Counted as true: marks that are `ok` and under 3 degrees off. That is 20 of 47. All 10 `hidden` ones agree with the rays, no joint was reached on any layer. Of the 10 `visible` ones, 6 agree. The other 4:

| Clip, time | NPC | Distance | Marked | Rays |
|---|---|---|---|---|
| 2, 16.4 s | 30 | 45.1 m | visible | head blocked on all three layers. 2.8 deg off, close to the limit |
| 2, 17.5 s | 31 | 44.9 m | visible | head blocked on all three layers |
| 2, 11.3 s | 0 | 9.3 m | visible | 3 of 7 joints reached, on all three layers |
| 3, 25.5 s | 55 | 10.1 m | visible | 7 of 7, but 1 of 7 on HERO_FIRE |

Nothing was adjusted to make them fit. Only the 24 NPCs nearest to the camera had 7 joints tested, the others just the head, so one blocked
ray decides for them. That goes by rank in the crowd, not distance: 7 joints at 37.8 m, one at 19.0 m. Chams needs an answer for "partly" and for NPCs outside the nearest 24.

## Decisions taken

- **The mod's settings stay as they are.** One extra run opens the ranges fully, to compare more NPCs.
- **Scripted presses:** the button is held from 0.8 s to 2.5 s of every 2.5 s, whoever is in front. With your own presses the mod starts with your stored gain (-0.0430 at 25).
- **"Settled" is 0.2 s after a lock.** The aim is measured from there. The limits in the suites are 0.5 degrees for half the time and 3% for the gain. They are there to notice breakage and are no aim score.
- **Parts of clips in `run.bat`:** the fastest turn (clip 1), your two presses with two pauses, the look straight down (clip 2), the restart, the 4 NPCs coming back (clip 3).
- **The reader for the mod is C++** (`clip.h`) and doesn't verify checksums. `recording.py` does.

## Self-check

| | |
|---|---|
| `run.bat` | ALL 47 PASSED, 2 min 6 s |
| `run.bat --whole-clips`, on the final code | ALL 50 PASSED, 3 min 13 s |
| `coverage.bat` | every suite measured. The DLL now runs 2500 of 4951 lines, 2366 in the coverage notes |
| `test_lab.py` | 47 tests, OK |
| Without clips | SKIP, exit code 2 |
| `planted.py` | 5 of its bugs tried, 5 caught. The full list wasn't run |

The plain `run.bat`, `coverage.bat` and `planted.py` ran before one last small change to the replay's Python files (labels for held cameras). The run with the whole clips came after it.

## For PROJECT.md

> 2026-12-27: lab replay built (stage 9 done, notes `docs/reviews/lab-replay-impl.md`). `tools\lab\replay.bat <clip>` plays a recording into the real DLL and says what the mod did.
> All three clips: heads and joints within 0.02 mm, the aimbot can steer the camera. `run.bat` has 6 replay suites (47 in all, about 2 min), SKIP without the clips. No mod change.
> Found, not fixed: the aimbot can delete a right gain when the button is pressed during a fast mouse swing, or after 6 frames of tiny growing distance. The user's presses zoomed to 30 and to 25 degrees,
> and the stored gain only fits 25. Open for chams: 2 `visible` marks at 45 m are blocked on every layer, and 2 at 9 to 10 m are only partly reached. Next: chams on replay.
