# Performance pass: implementation notes

Branch `perf` off `hook-fix` (`3e8be6b7`), worktree `ZHMModSDK-headbone`, pushed to `mine`. `BUILD OK`, no new C++
warnings. **Not installed, not run in the game. Every number here is from off-game benchmarks.** Whether the difference
from "mod not loaded" is within noise is open until the in-game test below is done.

## Result

`tools/perf` loads the real `AimAssist.dll` with a stand-in SDK and 300 fake NPCs within 100 m. Caches are flushed before
each frame, as the game would do. Median of 3 interleaved runs, 250 frames each, i5-11400F. Microseconds per frame.

| Features on | Game thread before | after | p99 before | after | Drawing before | after |
|---|---|---|---|---|---|---|
| nothing | 2.4 | 1.7 | 12 | 5 | 1.0 | 0.8 |
| boxes 60 m | 44.7 | 16.0 | 79 | 35 | 7.3 | 5.6 |
| + tracers | 44.0 | 15.8 | 90 | 30 | 9.6 | 7.6 |
| + skeletons 40 m | 173.2 | 93.0 | 289 | 144 | 15.3 | 11.4 |
| ESP 200 m, skeletons 100 m, 4 px | 192.8 | 106.9 | 288 | 156 | 49.6 | 45.1 |
| boxes, tracers, skeletons 40 m, aimbot ticked | 173.5 | 92.6 | 268 | 140 | 15.3 | 11.7 |
| same, aimbot tracking | 174.9 | 94.6 | 255 | 157 | 15.4 | 11.7 |

Raw output of everything here: `tools/perf/results.txt`. To repeat it: `build_bench.bat`, then `compare.ps1`.

- Look input detour, per call: 21.6 to 17.4 ns with all off, 46.7 to 31.9 ns with the aimbot ticked. Both include about
  the same cost for the fake hook itself. Calls per frame in the game: unknown, the timing log counts them.
- The lines drawn are byte-identical before and after in every row (hash of all vertices).
- **ESP, tracers, skeletons and aimbot together: about 190 to 106 us per frame** over both threads. For scale: a frame at
  100 FPS is 10,000 us. Spin and look down aren't in that number, the bench can't run them.
- **Spin and look down, timed on their own** on the game's skinning code (`spin_bench.bat`): under 10 ns per skinned NPC,
  about 0.3 us for 47 spinning and 0.5 us with look down, before and after. The game's own work there is 2.4 us each.
  Nothing to optimise.

## Commits

Each was measured against the one before it (median of 3 interleaved runs).

| Commit | What | Gain, us per frame |
|---|---|---|
| `3177d175` | timing code, off by default. **Baseline build** | costs about 0.1 idle when off, plus 1 to 2 ns per look input read. With features on, not separable from noise |
| `cb307acb` | actor pass: `ZSpatialEntity` looked up once per pass, not by name per NPC | 17 |
| `535eac82` | actor pass: prefetch 8 NPCs ahead | 4 to 6, less with skeletons on |
| `25fcd1bc` | bone reads: no 17-entry clear and full list scan on every small copy | 4 to 7 |
| `ad14e9fe` | bone reads: several pages per page query | 16 to 22 |
| `2947ed9d` | bone reads: prefetch the map and parent table | 5 to 9 |
| `a85785da` | `/Ob2 /GL`, `/LTCG /INCREMENTAL:NO /OPT:REF,ICF`, on this mod only. DLL 2.3 MB to 0.74 MB | 23 to 33 with skeletons |
| `433f968d` | frames between threads: copy the used entries only | 1 to 2 game, 1 to 2.5 drawing |
| `fe64d6ff` | **SDK**: no empty ImGui command list on every present | about 6 of CPU (separate benchmark) |

## Safety

- **Page checks: same rule.** `AskAhead` marks a page as checked only if it passes `CheckPages`' own test. Any other page is
  asked about again by the copy that needs it, `VirtualQuery` budget included. All later value checks, the torn guard and
  the `__try` are unchanged.
- **One timing difference.** The parent table and map pages are now checked just before the pose copy, not just after it.
  Still within the same read of one NPC. Checks are never shared between NPCs.
- **New tests** (`tools/headbone`): a guard, no-access or no-cache page behind each of the five pointers read in a batch is
  refused and left untouched. 318 checks pass (was 287).
- **Fault catching with link time optimisation:** `bench.exe ... faults` takes pose pages away while the real DLL reads
  them. The final build caught 20 of 20 access violations.
- Prefetch is a CPU hint and can't fault, also on a bad pointer.
- **SDK change:** the renderer already had an early return at this point for a hidden UI, so `PostPresent` already handles a
  skipped submit. It submits 4 empty frames first and skips from the 5th, and never while a texture waits to be freed. This one has no test
  of its own: the cost was measured on a copy of the calls (`run_empty_submit.bat`, RTX 2060). The gain is only there if the SDK really draws nothing with the menu closed. That
  should hold with `hide_sdk_menus = true` as installed, but it's not confirmed in the game.

All other off-game tests pass: tracers, spin pose, spin hooks, hook creation. The spin hook and creation tests also pass
built with the flags the mod now ships with.

## Not done, and why

- **Page checks shared between NPCs:** would save most of the remaining queries, but a page would be trusted for longer than
  now. That is a weaker check, so it needs the user's word.
- **`/arch:AVX2`:** not tried. The DLL would stop working on CPUs the game may support.
- **Idle steps** (under 2 us in total with all off) and line drawing: too small to be worth the risk.
- **Removing the nudge test, probe window and markers:** needs the user's word. They cost under 2 us idle.

## Not measured

- Anything in the game: FPS, 1% low, the real number of NPCs, the game's own `IsAlive` and camera calls.
- How many entities the game skins and how many inputs it reads per frame. The timing log counts both.
- The SDK's other costs: its ImGui frame on the window thread, its second renderer, its hooks. Test arm B below shows them.
- The bench guesses the type registry size (12,000) and where the interface sits in the list. Both affect the 17 us.

## Builds

In `C:\Users\superCookie\projects\hitman-aim\perf-builds\` (not in git), SHA-256:

| Folder | `AimAssist.dll` | `ZHMModSDK.dll` |
|---|---|---|
| `baseline` | `6d08810f907e75ff5da4b3efc18b45317edaea194b63713804fc286bc7fe951d` | `e8359a4c38f66be5daab20c185fe0ceffda02a82bff925e741f34d9c72dcfe10` |
| `optimised` | `2a355ae871d7ce275f1165bbe5dc9af3e150e85c772a30a9eda1f5e40bec97a0` | `93b65a0c010a101e8908c7886b7b0df0fa819f01c705a05c9ba247e4b9e55855` |

The installed `ZHMModSDK.dll` is a third one (`fd60a655...`), so swap both files each time.

## In-game test

Play offline throughout. Ask Agent 0 to swap the files, with the game closed. Four setups:

| | Setup |
|---|---|
| A | nothing loaded: `dinput8.dll` moved out of `Retail` |
| B | SDK from `optimised`, no `AimAssist.dll` |
| C | both files from `baseline` |
| D | both files from `optimised` |

1. Install [CapFrameX](https://github.com/CXWorld/CapFrameX). In its Capture view set a hotkey and a capture time of 60 s.
   The game should be the only entry under "Running processes" (put others on the ignore list).
2. In the game: V-Sync off, no frame cap (also none in the NVIDIA panel or RTSS), frame generation off, lowest resolution
   and render scale. That makes the CPU the limit, which is where the mod costs.
3. Pick a crowded mission and one save. Load it, don't move, don't touch the camera, wait 30 s, then capture. No menu open.
4. In C and D tick everything: boxes, tracers, skeletons, spin, look down, aimbot. `[perf] timing` stays off.
5. Order: A B C D, A B C D, A B C D. Three captures per setup, spread out, so heat and background tasks hit all four alike.
6. Note **Average** and **1% low** for each. CapFrameX also shows P1, which is a different number, so use the same one
   throughout.
7. Repeat A and D once at your normal resolution and settings.

**Reading it:** the spread between the three A runs is the noise. D passes if its average and 1% low are inside that spread.
D against C is what this pass gained. B against A is what the SDK costs without the mod.

A still camera covers the aimbot ticked, not tracking.

**Where the time goes in the game** (separate run, not for FPS): add this to `Retail\mods\aimassist.ini`, start the game,
play a minute in the crowd, then send the `[Perf]` lines from `HITMAN 3\ZHMModLoader.log` (the folder above `Retail`). The file is overwritten at each
start. What the table looks like: end of `tools/perf/results.txt`.

```ini
[perf]
timing = true
```

**Also check** that everything looks and feels the same, and that the menu opens and closes normally (Insert, F11), also
after a resolution change or alt-tab. The SDK change is in that path.
