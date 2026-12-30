**OK to install: `AimAssist.dll` `0d40bf82`, with the steps in `chams-menu-impl.md`.**

I tried to crash it and couldn't. Nothing here has to be fixed first. It has still never run in the game, so how it looks and whether a crowd stutters are open.

- **Don't skip install step 2** (taking `GlowProbe.dll` out).
- **One short hitch each time chams go on or off is expected** (L2). It is new: F2 in the installed chams doesn't have it. In test step 5, only count stutter that goes on while they are on.
- **Yellow text "the level has no glow settings" is a false alarm** if chams were on when you left the level (L3). Any other yellow text: close the game, as the test says.
- **The 5 microseconds with chams off: leave them.** That is under 0.1% of a frame at 140 fps.

# Review: chams in the menu

Reviewer: Agent 2. Read: `bd44d64..b98eecb` and the split drawing `238d112..e199ad6`. Exe 3.300.1.0, from a copy.
SEEN: read in the code or the exe. RUN: I ran it. INFERRED: follows from those, not observed.

## Findings

**Critical: none. High: none.**

| ID | Severity | Where | What can happen | How sure | Fix |
|---|---|---|---|---|---|
| M1 | Medium, open risk | `SplitDraw.cpp:152-154` | **Stutter in a crowd.** With up to 62 NPCs in view the game's glow drawing runs four times instead of once, more if they have over 1,024 shapes. The cost on the graphics card has never been measured | Number of drawings SEEN, stutter INFERRED | Test step 5. If it stutters, lower `c_MostDrawn` |
| L1 | Low | `ChamsSwitch.cpp:73-75` | **The hook can outlive the mod.** `Stop` takes the hook out first and unregisters the update second. If that update is switching chams on at that moment, it puts the hook in after `Stop` looked. The mod is gone and the hook goes on splitting everything of type 24. No crash: the hook uses nothing of the deleted object. After a reload, F2 on and off takes it out | RUN: the hook stayed, drawing and a level change went on without a crash | Unregister first, then `SplitDraw::Stop()` |
| L2 | Low | `SplitDraw.cpp:259`, `276` | **A hitch of about 32 ms at every switch on or off,** 4 to 5 frames at 140 fps. MinHook looks for the game's threads among all threads of the PC and stops them (from knowing the library, not read here). New with F2: the installed `GlowProbe` uses the hook only in its Num - test | RUN in a small program on this PC: 32 ms on average, 37 at worst. Not measured in the game | None needed. If it bothers: leave the hook in after the first time and only change the flag |
| L3 | Low | `ChamsSwitch.cpp:317-335` | **False warning.** Chams on, then into a scene without glow settings: the colours can't be put back, and "Chams: the level has no glow settings" stays on the screen until a level has them again. The test table says to close the game on yellow text | RUN with a made-up scene. Whether the main menu is such a scene isn't known | No warning when the colours are from an old level and the settings are missing |
| L4 | Low, known | `ChamsSwitch.cpp:77` | Unloading with chams on leaves glow and colours until the level is loaded again. It is in the notes and in the log | SEEN | None. Switch chams off first |
| L5 | Trivial | `ChamsSwitch.cpp:242` | Off isn't fully off while the game has a marked NPC put away: the NPC list is read in every update until that NPC returns or the level ends | RUN: 1.8 microseconds with 25 NPCs, 0.02 when really off | None. It is needed to put that NPC back |
| L6 | Trivial | `ChamsSwitch.cpp:20` | Num + typed into a number field of the menu also switches chams | SEEN | None |

L1 and L4 need an unload. With `hide_sdk_menus = true`, as it is set now, the SDK draws neither its console nor its mod list, and I found no other way to unload a mod while playing.

**Older, not from this change:** `UnloadMod` holds the mod loader's lock while it waits for a running update. If AimAssist's own update is saving a gain value just then, both wait forever and the game freezes. Read, not run. The chams update saves nothing, so it doesn't add to this.

## The six questions

**1. Threads: fine**
- **A level isn't taken down in the middle of an update.** The writes to the settings and the calls on models rely on that. The game's frame function (`0x44130`) runs the scene step first (`0x49480`) and the updates later (`0x44FCE`, `0x45088`, the only two calls to `0xF175E0` in the exe). `ClearScene` (`0xB1F60`) takes the game loop out of "playing" (`0x3197448`) before it takes anything down. SEEN, and it agrees with `PROJECT.md` entry 64. That the scene step is the only place that calls it is INFERRED: it is a virtual call, so I can't list all callers. The installed mods rely on the same.
- The flags at the end of `PutOn` are right in both orders: either `PutOn` sees the cleared level and pauses, or `OnClearScene` pauses after it.
- RUN: a level cleared in the middle of a colour change. The drawing is the game's alone at once, chams are off in the next level, and switching on again works. The lab already does the same for switching on.
- RUN: a drawing thread against switching, a new colour in every update and cleared levels. 252,634 split pictures, every type put back.

**2. Writes to game memory: fine**
- `Recolor` only writes a type we painted, and only while it still has our colours. The settings object is looked up again for every write.
- Node `+0x61` is only changed if it still holds the expected type, and is put back also when the drawing throws.
- No game pointer is used across a level change without being looked up or compared first.

**3. Hooks: fine**
- The bytes are checked before the hook is made and again before it goes in. A foreign hook is refused.
- MinHook shared with `Spin`: `Spin` queues its changes, chams switch directly. RUN: neither flips the other's hook, in four fixed orders and in 200 rounds each on two threads.

**4. Unload and reload: fine but for L1**
- The fix in `~AimAssist` is right. The pointer is cleared first, so the next load makes a new object.
- **Unregistering waits for a running update.** `RemoveDelegate` (`0xF17020`) takes the lock at `+0x80`, and the function that calls the updates (`0xF175E0`) holds it all the way through. So no update runs on a destroyed object. This was unknown until now.

**5. The rest of the mod with chams off: fine**
- Nothing of the game is written. Each update asks for the two keys and reads the loading stage, each picture has one test for text to draw.
- Lab benchmark with 300 NPCs, before and after: 1.8 to 5.8 microseconds with everything off, about 3 to 5 in the other scenes. ESP and tracers draw the same lines.

**6. Install steps: fine**
- RUN on copies of the real files: `[aimassist]`, `[recorder]` and `[sdk]` stay, `[glowprobe]` goes, `aimassist.ini` is unchanged. The rollback gives back all four files exactly.
- **If step 2 is skipped:** both mods listen to F2 and both go on. The old one paints type 23 green and 24 red, the new one hides 23 and paints 24. Expect wrong colours or glow that stays. The drawing isn't hooked twice: the old F2 doesn't use the hook, and whichever comes second is refused. Read, not run.
- **Run step 1 only once.** A second time, after step 3, it would write the new DLL over the backup.
- The rollback also takes back menu settings changed since the install.

## The split drawing, checked against the exe

- **Type 23 with reach 0 is never drawn.** The game drops everything that isn't nearer than the reach (`0x1340825`), so it takes no mark. The division by its fade distance, which is 0 too (`0x1341BA3`), only happens for things with a mark.
- **Marks:** 63 in one drawing. Type 24 takes one, type 29 takes two. 62 red or 31 green fit.
- **Parts to NPCs:** `FindParent` does the same as the game's two functions (`0xE32060`, `0x58E770`), also for large numbers the lab doesn't use.
- **Others that read `+0x61`:** the culling code (`0x12AFF80`) takes the same way for 23, 24 and 29, so our short change can't mislead it. `0x1244CA0` reads a byte at `+0x61` too. I didn't settle whether that is the same kind of object. The type is put back before the drawing returns.

## The DLL

- SHA-256 matches the notes. `Mods` hasn't changed since the commit it was built from.
- A fresh build of `main` has the same 148,801 lines of code apart from data addresses, which moved with the build stamp.
- All 98 functions it needs are in the installed `ZHMModSDK.dll`.
- Its glow test passes, and the attacks above ran on this very file. `build-aim.bat`: OK. `tools\lab\run.bat`: 53 of 53.

## Not checked

- Anything in the game: the look, opacity below 100%, the cost on the graphics card, `Spin` beside chams.
- The drawing in the lab is a stand-in that hands out marks by the game's tables. It draws no picture.
- Unload with the SDK's real mod loader, and both chams mods loaded together.
- A level that is really freed in the middle of an update. My tests only send the signal for it. See the first point under Threads for why it shouldn't happen.
- Closing the game with chams on.
- About a third of `tools/glow/scene.cpp` I ran but didn't read.
- My attack tests aren't in the repo. The one for L1 is worth adding with its fix.
