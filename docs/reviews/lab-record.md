# Game recorder: review

2026-12-26. Source `main` at `534e05b`, `Recorder.dll` SHA-256 `9ea8cfd6...fc93`, game 3.300.1.0. Report: `lab-record-impl.md`.

## Verdict: OK to install, for the test clip

Nothing found that should crash the game or corrupt its memory. **The 20-second clip is safe to record under the conditions below.**
"Safe" comes from reading the exe and from the lab. The ray call has still never run in the game.

Findings 1 to 4 should be settled before the full 8-minute session. None of them needs a new DLL for the clip.

**Conditions for the clip**

1. Install the DLL with the hash above. Step 2 of the install list has an old hash (finding 3).
2. `[recorder]` above `[aimassist]` in `mods.ini`, everything in AimAssist unticked.
3. The log has to say `rays: ok`. Otherwise don't record.
4. No restart, save load or quit while it records. Press F5 and wait for `Saved` first.
5. Stop if the mouse feels different after F5.
6. If the reader says `too few to compare` on the mouse line, the clip is **not** good, even though it ends with `no problems found`.

## Findings

| # | Severity | What | How found |
|---|---|---|---|
| 1 | Medium | The reader passes a recording that has no mouse input | reproduced |
| 2 | Medium | A mark up to 10 degrees off counts as `ok`, and nothing warns | reader reproduced, the rest read |
| 3 | Medium | Install step 2 has the hash of an old build | read |
| 4 | Medium | Restart and level load rest on two unproven assumptions | read |
| 5 | Low | Layer 13 is recorded for all objects. One of the game's two known layer 13 calls only asks for static ones | read |
| 6 | Low | "Nothing in the way" can also mean a hit the game threw away | read |
| 7 | Low | Positions can be one update old, and the file doesn't say so | read |
| 8 | Low | Quitting the game while recording isn't tested | read |
| 9 | Low | Small things in the session | read |

**1. Mouse input missing, no problem reported.** `tools/lab/recording.py:328`.
With fewer than 60 frames of mouse movement it says "too few to compare" and counts that as good. If `[recorder]` ends up under
`[aimassist]` with the aimbot ticked, AimAssist answers first and the recorder sees no look calls at all.
I set the mouse values and read counts of a good test recording to 0: `no problems found`, exit code 0.
The read counts are already in every frame, but the reader never looks at them. It should report playing frames with 0 reads, frames with more
than one, and values that stay 0 although they were read.
More than one matters because only the last read of a frame is kept, whatever controller it was for (`Recorder.cpp:551`, `555`, read from code).
The nudge test saw exactly one read per axis and frame in the game (`aim-nudge-test-impl.md:362`), so I don't expect it.

**2. A mark can go to the wrong person.** `Capture.h:20`, `Recorder.cpp:219`, `Recorder.cpp:261`.
The nearest NPC within 10 degrees of the crosshair gets the mark. At 10 m that is up to 1.8 m to the side. It can also be someone behind a wall.
The message after a mark shows the number and the distance, not the angle. The reader prints the angle but never warns: with every mark moved
to 9.5 degrees it still finds no problem.
Likely case: crowd extras are probably not in the actor list (not verified). Marking one in step 8 would then mark the nearest real NPC.
Until this is fixed, only mark someone who wears the small number, and treat marks over about 3 degrees as suspect. The 3 is an estimate.

**3. Old hash in the install list.** `lab-record-impl.md:170` says `f0e7d84f...`. The right one, `9ea8cfd6...`, is only in the note at the top.
Whoever follows the steps gets a mismatch on the right file. A rebuild can change the hash again, so check it on the day.

**4. Restart and level load.** `Recorder.cpp:319`, `381`, `563`.
The game destroys and recreates its physics scene inside `ClearScene`, and the ray function uses it without a null check. The recorder stops
before that body runs, which is right **if** `ClearScene` runs on the same thread as the play update. I could not prove that from the exe.
The second assumption is the 15 updates: a level that takes longer to come down while the stage says "playing" would still be read.
Either one going wrong is a crash. It matters for step 13, not for the clip. Do the restart last, in its own short recording.

**5. Layer 13 isn't exactly the game's own question.** `RayCaster.cpp:75`.
Input field 0x24 picks the objects: 0 = all, 1 = static only, 2 = moving only. The recorder sends 0. Of the two layer 13 calls I could identify,
`0x42918C` sends 0 and `0x694135` sends 1. So a door or a car can block a recorded ray where the second one would pass.
For "can I see this person", 0 is the better choice. Don't read the layer 13 numbers as "what the game's guards see".
The layer 3 and 5 calls I could identify all send 0, like the recorder.

**6. What "nothing" means.** The game also returns "no hit" when the closest thing has no entity, or lies at the very end of the ray.
Byte 0x52 is 0, which most likely ignores the back of a mesh. Such a wall reads as visible. The game's own calls send 0 as well, as far as I
could tell, so it sees the same. The `hidden` marks are the check for this.

**7. Age of positions.** `Capture.cpp:186`, `207`, `274`. The recorder copies the stored matrix and skips the game's "needs an update" flag.
That is the right choice, because asking for a fresh one writes to the game. The flag itself could be recorded. AimAssist reads the same field.

**8. Quitting while recording.** `Recorder.cpp:107`. The destructor then waits for the writer thread while the process shuts down. I expect
that to return at once, but it is not tested. The file would lack its end mark, and the reader says so. Unloading the mod by hand has the same
race as the other mods here (`PROJECT.md`, entry 11).

**9. Small things.**
- Marks dropped in a pause or a load are only shown on the screen, not written to the file.
- A body on the ground can fail the bone limits (`BoneRead.cpp:81`, head at least 5 cm above the feet). Its marks then say `no rays`.
- The SDK's own mod list rewrites `mods.ini` in any order, which can undo condition 2. Don't use it.

## The six points the report was least sure of

| Point | Result |
|---|---|
| Output struct, and a zero-length ray releases the last hit | **Confirmed** in the exe. The release happens before the length check and before the manager is used |
| Casting next to the game's physics | **Supported.** See the lock below. Not run |
| 0x30 is an entity ref, and the parent walk | **Supported.** A wrong ref ends as "not identified" or "something else". It can't name a wrong NPC, because it has to equal that NPC's own ref |
| Nothing read between clear and next level | **Not provable here**, finding 4 |
| A mark reaches the file once | **Confirmed** by reading and by the lab |
| 20 ms between writes | **Fine.** A crash loses about that much, the frames before it stay readable |

## Checked and fine

- **Ray function:** right object, slot 20, right address. All input and output offsets the recorder uses match, including the byte at 0x52.
- **Layer table:** I ran the game's own setup code step by step. Layers 13, 5 and 3 come out as `da020c4f`, `ca604c7f` and `ce632fff`, exactly as in
  the report. I found no other code that changes the table through the manager.
- **Lock:** the calls around the ray get a source file and a line number, and the same pair wraps other reads. A second pair wraps changes. That
  fits PhysX's read and write lock. Strong support, not proof.
- **Shutdown:** the manager pointer goes null, the recorder checks it every frame, and the release call is safe with null.
- **Mouse detour:** always passes the call on unchanged, in any load order. Detours are removed before the mod is deleted. No value is counted in two frames.
- **Writer:** ring buffer order and bounds, F5 pressed fast, disk errors, dropped frames. Joints over 32 m are left out, not wrapped around.
- **"Not tested" is never read as visible.** Each NPC has its own state for it.
- **Install:** all 15 functions `Recorder.dll` needs are in the installed `ZHMModSDK.dll` (`2eb67b7a...34b8`). `AimAssist.dll` is `40f40be2...63af`. Both are as
  `PROJECT.md` says. The recorder isn't in the game folder.
- **Build:** the DLL is newer than every source file, and no source has changed since.
- **Lab:** 41 of 41 pass. It compiles its own copy of the DLL (`1d8926a5...95cf`), so the exact file to be installed has not been run by any test.

## Could not check

- Anything that needs the game: whether casting is safe there, what 84 rays cost, whether F5 to F8 are free, how the sign looks.
- Which thread runs `ClearScene`, and how long a level takes to come down.
- All of the game's analog input function. The parts I read only look the value up. The recorder makes it run one extra time per read, hence condition 5.
- Whether every object is tagged with its layer the way the table expects. The reader compares each hit with the table, so the clip will show it.
