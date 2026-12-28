**OK. The installed build is safe to keep for the short test. No rollback now.**

I looked for a way this could crash the game and found none. It hadn't run in the game yet when I checked (2026-12-28, 16:52), so "OK" rests on reading the code and the exe, and on tests with a stand-in for the drawing. Whether it looks right, and whether it stutters, only the game can show.

- **Try it in a quiet spot first, not in a crowd.** The most likely trouble is stutter. **Num +** (or F2) switches everything off, in any test. Press it once: a second press turns the old chams on.
- **If the game freezes or crashes:** close it and copy `projects\hitman-aim\glow-builds\bb45e4c6\GlowProbe.dll` over `Retail\mods\GlowProbe.dll`. That is the rollback.

# Review: split colour chams

Reviewer: Agent 2. Diff `86318f5..25ceb04 -- Mods/GlowProbe tools`, plus the older chams code it leans on. Exe 3.300.1.0, read from a copy.
SEEN: read by me in the code or the exe, or run by me. INFERRED: follows from that, not observed.

## Findings

**Critical: none. High: none.**

| ID | Severity | Where | What can happen | How sure | Fix |
|---|---|---|---|---|---|
| M1 | Medium | `SplitDraw.cpp:164-169` | **Stutter with many NPCs.** Each shape costs three more draws: two marks and one colour. The cap is 124 shapes, so up to 372 draws for each view that draws glows. By the notes each one covers the full screen. Nobody has measured it | Draws and cap SEEN, full screen from the notes, stutter INFERRED | Measure in the test. If it stutters, lower the 40 NPCs or the cap |
| L1 | Low | `SplitDraw.cpp:162-175` | If the second drawing throws and something further up swallows it, the types stay at 29 and `g_IsBusy` stays true. The split is then dead until the game restarts, and those NPCs stay green. Without something swallowing it, the game would crash, as it would for the same fault in its own drawing | Missing cleanup SEEN, the case INFERRED | Put types and flag back in a `__finally` |
| L2 | Low | `SplitDraw.cpp:134-140` | The type is checked with a guarded read, then written without a guard. A node freed between the two would crash the game. I found no thread that can do that (see Threads) | Code SEEN, no way to reach it found | Guard the write too |
| L3 | Low | `Chams.cpp:251-262` | If taking our type off fails, `m_Type` is already 0, so it is never tried again. That NPC keeps the glow until the level is loaded again, and the text over them blames the game | SEEN. The notes admit it | Clear `m_Type` only once it is off |
| L4 | Low | `GlowProbe.cpp:494-500`, `187-197` | When a level is cleared, the hook stays in until the next update in play, so it also runs in loading screens. It keeps nothing from one picture to the next, so I found no harm | SEEN | A separate "paused" flag, set in `OnClearScene`. Not `g_IsOn`: `Stop()` takes the hook out only if that is still true |
| L5 | Low, looks | `SplitDraw.cpp:164-165` | The drawing adds a linked part to its parent only if both are in the same call. With more than 31 shapes, a part can land in another call and stay red | Rule SEEN, result INFERRED | Keep linked parts together |
| L6 | Low | `GlowProbe.cpp:142-151` | Unloading the mod with chams on leaves glow and colours in the level until it is loaded again. It says so in the log | SEEN | None needed. Switch chams off first |

None of these has to be fixed before the short test. L1 to L4 are small and belong in stage C.

## What I checked and found fine

**Threads** (the notes had part of this as inferred, it is now SEEN)

- `0x1199A30` is the renderer's own thread. It handles messages (`0x123D830`) and draws pictures (`0x1194F80`) one after the other.
- Both ways to the glow drawing that I found start in `0x1194F80`: the camera node `0x11DF110`, and `0x12D9E82`, which the notes don't mention. They run one after the other, so two views can't draw at once.
- `0x1194F80` takes two locks at its start (`0x1194FC1`, `0x1194FF6`) and gives them back at its very end (`0x1197CA8`, `0x1197CD2`). The whole drawing lies in between.
- Nodes are taken out in message 5, on the same thread, and in the level teardown (`0x123B1C0`, `0x123B760`). They are renumbered in `0x11B5640`. Teardown and renumbering first go through `0x11986D0`, which waits for the renderer and takes the same two locks. **So neither can happen while a byte is at 29.**
- The renderer's own destructor (`0x1190330`) cleans up too. It belongs to closing the game, not to play. INFERRED
- The only direct write to a node's type I found in the renderer's code is `0x123D536`, reached from messages and node destructors. The culling code reads the type, but treats 24 and 29 alike.

**The second call**

- All 12 arguments match the game's own call at `0x11E6F1D`. In the built DLL, all eight on the stack are written again before every call. That matters, because the drawing uses some of those places as scratch.
- The copied list has the right layout in both forms. The function only reads it, and never grows or frees it.
- 31 shapes with 2 marks each are 62 of the 63 there are.
- Every call clears its marks picture and the stencil, but not the depth (flags `0x20001`), so no marks carry over. It gives its picture back to the pool and restores the camera matrix and the drawing state.
- **Resource states:** each texture keeps its own state. The switch function (`0x12478C0`) compares it with the new one, does nothing if they are the same, and stores the new one. So the second
  call starts from what the first one left. That the drawing's textures use this function is INFERRED: it sits in the slot the drawing calls, with the same arguments.
- **View fields:** it sets two (`+0x120`, `+0x644`) to 0. The game's own call does the same just before, so ours leave nothing new.
- Constants come from an allocator that grows.

**Restore**

- The function has one return, so each normal way out reaches the restore. It only touches bytes that are still 29.
- A level can't be torn down in between, because of the locks above.

**Hook life**

- On and off: MinHook stops the other threads for a moment and moves one that stands in the patched bytes. The mod has its own copy of MinHook, separate from the SDK's.
- A thread inside the hook during an unload is safe, because the DLL stays loaded. After a reload the old hook is used again.
- Another hook that was there first: refused. One put over ours: left alone.
- A drawing within ours is only passed on.
- If there is no memory near the exe, as with the anti-aim on 2026-12-21, the split stays off and says why.

**Reads:** a negative node number, an empty node, more than 4,096 items and shape 125 are all handled. An NPC listed twice does no harm. I found no off-by-one, and no pointer is kept from one picture to the next.

**Putting back types and colours**

| | Result |
|---|---|
| Switched off | the hook goes first, then types and colours in the same update. L3 is the exception |
| An NPC dies | loses the type at the next update |
| Level change, restart, load | `ClearScene` leaves a note. The next update stops the split and forgets the NPCs without calling anything on them. Colours that stayed are put back once the level is ready |
| 47 dies | nothing special happens until the level is cleared. I found no harm in that |
| Mod unloaded | see L6 |

The game's own type isn't lost: if it changes one while ours is on, the change is remembered and comes back when ours goes (`0x11C7B30`, `0x11C7AA0`). SEEN

**Online:** nothing in the change touches it. It writes no files.

**The installed file:** SHA-256 starts `c253da32`, as in the notes. A build made at 14:36, seven minutes later, has exactly the same code. Only build stamps differ.

**Tests I ran**

- `glow_test.py` on the installed build's DLL: 163 checks, all passed.
- `tools\lab\run.bat`: 55 of 55 passed.
- `build-aim.bat`: BUILD OK. Nothing was installed.

## What the tests don't prove

The drawing in `tools/glow` is a stand-in. It notes what each call is given. So the tests show that the arguments are right, that everything is put back, and that wrong builds and foreign hooks are refused. They don't show:

- what is drawn, or that green covers red,
- what the graphics card does with it, or how long it takes,
- anything with two threads. The test has only one, so the thread result above comes from reading alone.

## What I couldn't check

- Anything on the screen. There was no in-game result in `PROJECT.md`, `docs/logs/` or `ZHMModLoader.log`.
- The size of the renderer's pool of texture slots. It grows in blocks. When it is full, the renderer waits and tries again, so running out would look like a freeze, not a crash.
- Writes to a node that cover the type byte as part of a larger write, or go through a calculated address. I searched for direct writes of that one byte.
- Whether anything above the drawing swallows exceptions (L1).
- Mirrors, scopes and camera screens in practice.

## Entry for PROJECT.md

> 88. 2026-12-28: Agent 2 reviewed the split colour chams (`docs/reviews/chams-split.md`): OK, keep `c253da32` for the short test, no rollback. No Critical or High. Medium: the cost with many NPCs isn't measured. Low: no cleanup if the second drawing throws, an unguarded write, a failed take-off is never retried, the hook stays in while loading. Threads checked in the exe: nodes can't be destroyed or renumbered during the drawing. Own runs: glow 163 checks, lab 55 of 55, BUILD OK. Next: the test of under 3 minutes in `docs/reviews/chams-split-impl.md`, in a quiet spot first.
