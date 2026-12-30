**OK to install: `AimAssist.dll` `5ce2e257`, with the steps in `active-track-impl.md`.**

I found no way to crash it that can happen in the game as far as we know it. Nothing has to be fixed first. It has still never run in the game.

- **A green line isn't proof (M1).** Behind something the game keeps no object for, the line says open. The recordings show no clear case of it, but whether the black planter is in them isn't known. Write down its colour in test step 4.
- **White means "not known" (L2).** A short flash is expected. A line that stays white on one NPC means his head can't be read, and with him locked the log says so. Report it if most lines stay white.
- **Run the install steps only once.** A second time would write the new DLL over the backup.
- **Next round, whatever the planter does:** the second ray on layer 3 from the notes. It closes most of M1 for almost nothing.

# Review: Active track

Reviewer: Agent 2. Read: `b24ee01..0b7203c`, `RayCaster`, `BoneRead`. Exe 3.300.1.0, from a copy.
SEEN: read in the code or the exe. RUN: I ran it. MEASURED: from the three recordings. INFERRED: follows from those, not observed.

## Findings

**Critical: none. High: none.**

| ID | Severity | Where | What can happen | How sure | Fix |
|---|---|---|---|---|---|
| M1 | Medium, known | `SightTracker.cpp:242-252` | **Green behind something solid.** The game's ray finds the nearest thing, then looks up its object. Without one it answers "nothing hit". The spec says never to show open on a guess | SEEN. How often: see below | After a clear layer 13, one ray on layer 3. If that hits nothing at all: `Unknown` |
| L1 | Low | `SightTracker.cpp:188` | **A write past the end of the list** if the game ever lists the locked NPC twice while 100 others are tracked: 102 entries in 101 places | SEEN in the code. MEASURED: no NPC was ever listed twice | Only take the first match: `m_Count == 0 &&` in front |
| L2 | Low, by design | `SightTracker.cpp:238` | **A line in the box colour though the NPC is in plain view,** because his head can't be read. **Short:** the game is writing the pose just then. The locked NPC: one frame, every one to three minutes. Everyone with 100 NPCs: one line for about 0.1 s, every 10 s or so. **Long:** the head is too far from the feet to be believed (`implausible offset`), and it stays white until that ends | MEASURED, of 1.75 million reads. Short: 190, each fine again in the next frame. Long: 3,664, all from four NPCs in one recording, 7.4 s each, from the moment they appeared, down to 3 m away. The rates are INFERRED | None needed. If the flashes bother: keep the last colour for one failed read |
| L3 | Trivial | `BoneRead.cpp:63` | Head reads, now many more, share one slow memory check per frame with the skeletons, which come after them. A skeleton could be missing for a frame | SEEN. MEASURED: no read ever needed it and failed | None |

## M1: how often, and what the fix can do

- **It can't be told from the ray itself.** The game empties the output first (`0x140040460`) and fills it only after it has found the object (`0x10FB3A5` to `0x10FB3D2`, then `0x10FB840`). In between it writes nothing. So the notes are right, and there is no cheaper way than a second ray. SEEN.
- **Layer 3 should always hit something,** at the latest the NPC. Of 48,744 heads that layer 13 calls clear, layer 3 hit nothing for **20**, each for one frame, on 18 NPCs. MEASURED. Mostly every joint of the NPC was missed at once. Eight were NPCs in the frame they appeared, three were NPCs from L2 as their heads became readable. That looks like bodies the physics didn't have yet, not like something solid in the way (INFERRED). So the recordings show no clear case of M1.
- So in those levels the fix would turn 20 of 48,744 open lines white for a moment, and cost one more ray per clear head: about 0.05 ms a frame with 101 NPCs.
- **It closes most of M1, not all.** Layer 3 gives only the nearest hit too. For 8,866 of the 48,744 (18%) it stopped at another NPC or something else first, and that says nothing about what is behind. It also doesn't stop at the game's invisible "AI vision blockers", which layer 13 does.
- **It won't help if the ray really goes through the planter.** Then layer 3 reaches the NPC too. The line in the log is the same in both cases ("open"), so only the second ray can tell them apart.

## What I tried

**1. The ray call: fine**
- `Release` works: a ray without length first gives back what the last hit left, then returns (`0x10FB167`, `0x10FB1D9`). SEEN.
- The game locks its physics around the ray (`0x10FB334`, `0x10FB38E`). The file name it passes is `collisionmanagerphysx.cpp`, so the "GUESS" in `lab-record-impl.md` that this is PhysX's read lock is very likely right.
- A coordinate that isn't a number would come back as "nothing hit", so as open. It can't get there: the camera is checked in `Update`, the head in `BoneRead`. SEEN.
- The collision manager is looked up again for every ray and compared before every update's rays.

**2. Which NPC is which: fine**
- The game's runtime ids: 323 NPCs, never two with the same id in a level, never an id that changed. Each recording has one NPC with id 0, which is handled. MEASURED.
- The locked NPC is found by the same address the aimbot uses, compared as a number only.

**3. Level change, pause, unload: fine**
- `OnSceneCleared` is passed on with ESP off too, so switching Active track on during a load still waits.
- With Active track off the 15 updates don't count down. They start when it is switched on: about 0.25 s of white, harmless.
- After a pause the whole gap counts, so all are asked in the first update. No old colour stays.
- Nothing has to be cleaned up on unload. The update is unregistered first, and that waits for a running one (`chams-menu.md`).

**4. The body check: good enough**

My own test, with other body widths than the notes, on 47,070 clear heads:

| | Rule says hidden | Rule says open |
|---|---|---|
| A body covers the head | 912 | **32 wrong** (3.4%) |
| Nobody covers it | **935 wrong** (2.0%) | 45,191 |

- Somebody's **head** in front of the head: 443 of 443 found.
- The four NPCs from L2 count as standing where their feet are, though the body may be somewhere else. So a line past them can be wrong either way. My table leaves out 1,674 heads with somebody near the line whose body wasn't recorded.
- The quick test in `IsFarBeside` uses the feet only, so it can miss somebody leaning over. That costs 7 of the 944. Not worth a change.

**5. The rest of the mod: fine**
- The picker for two options was rewritten for any number. The other one (recoil) still passes its tests.
- The list for drawing and the box colour are copied under the lock that was there before. The picker and the chams' colours are read without one, as the notes say: at worst one frame in a mixed colour.
- No hook, no write to the game, nothing online.

## Claims checked

| Claim in the notes | |
|---|---|
| 2.2 to 2.8 microseconds per ray, 99% under 6.2 | right |
| Layer 5 is blocked for 57 heads that layer 13 calls clear | right |
| 636 rays through something transparent | right. All of them glass or not, that isn't known |
| Lab 58 of 58, build OK | right, RUN. The preview's 168,251 checks are the lab's `menu` suite. My build only had to redo parts of the SDK and showed one of the two known warnings (`binrw`) |
| Our part costs 0.14 ms with 131 people | about right: 0.15 to 0.16 in five runs with nothing else running |
| Off costs about 1 microsecond | right with everything off or only boxes and tracers. With skeletons at long range or the aimbot it is more: up to 8 microseconds on the game's thread and 4 for the drawing, about 0.1% of a frame at 140 fps. Against `b24ee01`, 300 NPCs, five rounds, same lines drawn |
| The DLL is `Mods` at `0b7203c` | right: same SHA-256, and the same 151,904 instructions as the build of `main`, numbers and addresses not compared |
| All 99 functions are in the installed `ZHMModSDK.dll` | right |
| Install and rollback | RUN on copies: hashes as in the notes, the rollback gives back both files exactly |

The 22 planted mistakes I didn't run again.

## Not checked

- Anything in the game: glass, fences, the planter, the cost, how the thicker line looks.
- The lab's ray is made up. It answers "hit" also for things without an object, so **no lab test can show M1**.
- L1 by running it. I only read it.
- Rays from `AimAssist` and `Recorder` in the same frame.
