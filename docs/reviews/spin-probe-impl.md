# Spin probe: implementation notes (log only)

Branch `spinprobe` in `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone`, off `ready` (`eca0163d`). Local
commits only, not pushed:

| Commit | What |
|---|---|
| `991d5c4e` | pass-through hooks and the record ring (not wired up yet) |
| `dfa93a36` | game-thread drain and once-a-second state log, Start/Stop from AimAssist |
| `3536ebc6` | the checkbox under ESP > Advanced |
| `168411f3` | rig check (parent `-1`) at tick and on disguise change |
| `3c6d9b3d` | 47's job moved into its own function so every other entity tail-jumps to the original |
| `2e872faf` | first-tick setup timed and logged; `block+0x40` read only where the game reads it; stale records dropped on tick |

Files: new `Mods/AimAssist/Src/SpinProbe.h` and `SpinProbe.cpp`. Three lines each in `AimAssist.cpp` (include, `Start`,
`Stop`) and `Ui.cpp` (include, separator, `DrawControls`). No CMake change, because `Mods/AimAssist/CMakeLists.txt`
globs `Src/*.cpp`. Nothing in `ZHMModSDK/` changed.

Build: `BUILD OK` with no warnings from our code at the project's level. I also built SpinProbe.cpp alone at `/W4`.
The only hit in our files was C4324 ("structure was padded due to alignment specifier") on `Ring<256>`. That padding
is intentional: `alignas(64)` keeps the producers' head and the consumer's tail on separate cache lines. Every other
`/W4` warning came from SDK headers.

`dumpbin /imports` shows the same DLLs as before: `ZHMModSDK.dll` and `kernel32.dll` / `KERNEL32.dll`. These kernel32
functions are new: `CreateToolhelp32Snapshot`, `Thread32First`, `Thread32Next`, `OpenThread`, `SuspendThread`,
`ResumeThread`, `GetThreadContext`, `SetThreadContext`, `FlushInstructionCache`, `GetSystemInfo`, `HeapCreate`,
`HeapDestroy`, `VirtualAlloc`, `VirtualFree`. All of them are MinHook's own. `Sleep` is also new, used by `Stop`.

## Corrections to the static notes

1. **`BuildSkinningMatrices` (`0xe72ee0`) has seven argument slots, not six, and `pTransformBlock` is the 7th.**
   - Both call sites (`0x11cf81b`, `0x11cf99a`) write `pPose` to caller `[rsp+0x20]` (slot 5) and `[entity+0x278]` to
     caller `[rsp+0x30]` (slot 7).
   - They never write `[rsp+0x28]` (slot 6).
   - The callee reads `[rsp+0xb0]` and `[rsp+0xc0]` after `push r14; push r15; sub rsp,0x78` (0x88 bytes). Those are
     entry `[rsp+0x28]` and `[rsp+0x38]`, i.e. slots 5 and 7.
   - spin-part-c.md says "sixth" and gives a 6-parameter signature. Part C's own stack offsets agree with slot 7, not
     slot 6.
   - A 6-parameter detour would have read garbage as `pTransformBlock`, and its call to the original would have left
     slot 7 unset. The detour is declared with seven `uint64_t` slots and forwards all seven.
2. **`BuildSkinningMatrices` has exactly two callers, both in `0x11cf7d0`** (`0x11cf827` and `0x11cf99f`; a search of
   `text.asm` for `call/jmp 0x140e72ee0` finds only these). So the inner detour runs only inside a skinning job.
3. **`pBoneRig` (`r9`) is the bone data object.** The callee reads `[r9+0x78]` / `[r9+0x80]` and turns the difference
   into an int32 count (`sar rbp,2`). That is the parent table layout `BoneRead.cpp` uses at bone data `+0x78/+0x80`.
   The probe records `r9` as a number and compares it with the bone data the rig check reaches from the player.
4. **For call 0, `pPose` is not read from `[entity+0x228]` directly.** It is the return of the entity's vtable call
   `+0x368` (`0x11cf809`). Call 1 does use `[entity+0x230]` (`0x11cf990`). The probe logs whether each call's `pPose`
   equals either field, so C2 is answered either way.
5. **MinHook is linked statically into AimAssist.dll** (vcpkg triplet `x64-windows-zhm`: `VCPKG_LIBRARY_LINKAGE static`;
   `ZHMModSDK` links `minhook::minhook` PUBLIC, so the mod gets its own copy). `MH_Initialize` in the mod therefore
   initialises a private MinHook and returns `MH_OK`, not "already initialised". Both results are accepted. It is never
   uninitialised.
6. **The SDK does not export a pattern search to mods.** `Util::ProcessUtils` is internal (no `ZHMSDK_API`). The probe
   has its own exact-match scan over the main module's `.text`, which counts every match.

## Pattern uniqueness (offline)

I scanned `re-work\HITMAN3.exe` with Python (`-I`, plain `bytes.find` loop over the raw `.text` section at VA `0x1000`,
raw size `0x1b62800`). File SHA-256 `2856380E…DF24F8F`, PE timestamp `0x6B128685`:

| Function | Pattern (24 bytes) | `.text` hits | RVA | Whole-file hits |
|---|---|---|---|---|
| `ZLinkedEntity::BuildSkinningMatricesJob` | `40 53 55 56 57 41 55 48 83 EC 70 48 8B F1 48 8B 09 48 8B 01 FF 90 58 03` | 1 | `0x11cf7d0` | 1 |
| `BuildSkinningMatrices` | `48 8B C4 41 56 41 57 48 83 EC 78 4C 8B 94 24 B0 00 00 00 4D 8B D9 45 8B` | 1 | `0xe72ee0` | 1 |

The pause flag RVA `0x31977d0` lies in `.data` (VA `0x22ac000`, size `0x2564b88`).

In game, the first tick repeats the scan over the live `.text` and logs both counts and the RVA it found. It installs
nothing unless both counts are exactly 1 (`CreateHooks`, SpinProbe.cpp line 274).

## How it works

### Hooks: install, enable, disable, unload

- **Nothing at load.** `Start` (from `OnEngineInitialized`) only records the module base and the PE-timestamp build
  gate (`m_Bones.IsRightBuild()`), and registers the probe's frame update.
- **First tick** (UI, `SetEnabled`, under `g_HookMutex`):
  1. Scans both patterns.
  2. Calls `MH_Initialize`.
  3. **Pins AimAssist.dll** with `GetModuleHandleExW(FROM_ADDRESS | PIN)`.
  4. Creates both hooks with `MH_CreateHook` (disabled).
  5. Enables both with `MH_QueueEnableHook` ×2 and one `MH_ApplyQueued`, so both flip in a single thread freeze.

  If a pattern is missing or ambiguous, or a MinHook call fails, nothing is enabled. The status line says why, and the
  checkbox is greyed out.
  This setup is one-off work on the render thread (the UI callback that ticked the box): two byte-by-byte scans of
  about 28 MB of `.text`, then MinHook suspending every thread to patch. Expect one short freeze on the first tick
  only, probably tens of milliseconds. It is logged as `[SpinProbe] setup took X ms`. This is the only place the probe
  logs or allocates on the render thread, and it is not in the detours.
- **Untick:** `MH_QueueDisableHook` ×2 and `MH_ApplyQueued`. The target entity is cleared.
- **Tick again:** re-enables the existing hooks. `MH_RemoveHook` and `MH_Uninitialize` are never called.
- **Box not saved:** it is off on every launch, so a crash can't re-arm it at startup.
- **Mod unload** (`~AimAssist` → `SpinProbe::Stop`):
  1. Unregisters the probe's frame update.
  2. Disables both hooks if they are on.
  3. Waits up to 1 s (`Sleep(1)` loop) for the 47-job in-flight counter to reach 0.
  4. Logs `[SpinProbe] stopped: …`.

  Once the hooks have been created, **AimAssist.dll stays mapped after the SDK's `FreeLibrary`, because it is
  pinned**. A worker thread that is inside a detour when the hooks are disabled returns into code that still exists.
  Without the pin, that is a likely crash: MinHook's disable only moves instruction pointers out of the patched
  prologue and the trampoline, not out of our detour body.
- **Side effect of the pin:** re-adding AimAssist in the same session reuses the same DLL image, and its statics are
  not re-initialised. `Start` resets the probe's own state (status, drain), and the created hooks are reused. Other
  AimAssist statics also survive. I have not tested a reload.
- **If the probe was never ticked** the DLL is not pinned, and unload works as before. The probe adds only an
  unregister of its own frame update, the same pattern AimAssist already uses for its own.
- **Earlier unload crash:** the pin can only stop one cause of it (code unmapped under a running detour). It does not
  fix whatever caused the crash the user saw before. That cause is unknown and unchanged.

### Outer detour (`0x11cf7d0`), every skinned entity, every frame

- **Not 47's job** (`job == null`, target `0`, or `[job+0x00] != target`): tail-jumps to the original. Checked in
  the built DLL: `OuterDetour` is `push rbx; sub rsp,20h; …; add rsp,20h; pop rbx; jmp rax`. Our code is not on the
  stack while the original runs.
- **47's job:** goes to `RunPlayerJob` (noinline). It does an in-flight `++`, a job serial `++`, reads `[job+0x10]`
  (the previous pool entry; the game reads it at `0x11cf8be`), and sets the `thread_local` state through a scope guard
  that restores the previous values. Then it calls the original with the same `job` pointer and returns its `rax`.
- **Target:** the target is `[ZHitman5+0xC0]`, refreshed by the game thread only, into `std::atomic<uintptr_t>`. The
  render side compares it and never dereferences it.

### Inner detour (`0xe72ee0`), called twice per skinned entity per frame

- **First test:** `if (t_Entity == 0) return original(all seven slots)`. The built DLL compiles both exits to
  `jmp r10` with the stack slots untouched, so slots 5 to 7 reach the original exactly as the game wrote them.
- **Inside 47's job:** `Capture` builds one 64-byte POD `Record` on the stack and pushes it into the ring. The record
  holds:
  - thread id, job serial, call index, `nBoneCount` (`r8d`), and `r9` as a number;
  - whether `pPose` equals `[entity+0x228]` / `[entity+0x230]` (compared, never followed);
  - whether `[job+0x10]` was non-null;
  - `pPose->m_nCount` (`+0x10`), `m_bHasTail` (`+0x18`);
  - `pTransformBlock+0x40`, read only when `pPose` is non-null and `m_nCount > 0`. The game returns before it loads slot
    7 when either fails (`0xe72eff`, `0xe72f0c`), so the probe reads nothing the game doesn't;
  - bone 0's rotation and translation (8 floats from `m_pTransforms[0]`), read only when `pPose`, `m_pTransforms` and
    `m_nCount > 0` all check out.

  The reads sit in `__try/__except(ACCESS_VIOLATION)`, which costs nothing unless it fires; a fault sets a flag in the
  record. Every pointer it follows is one the game hands to this function and reads itself (`[r10+0x10]`, `[r10+0x8]`,
  `[r10+0x18]` at `0xe72f05..0xe72f7d`; the block at `0xe726df`). The entity fields at `+0x228` and `+0x230` are read
  as values, inside an object the game reads up to `+0x288`.

### Ring and drain

- **Ring size:** `Ring<256>`, a bounded multi-producer / single-consumer queue (Vyukov style: a sequence number per
  slot, a CAS on the head). There is no lock and no allocation. More than one producer is possible because 47's job
  can run on a worker in one frame and on the render-prep thread in the next.
- **Full ring:** `TryPush` returns false and `g_Dropped` goes up. The drop count is in every records line (`dropped
  N (new M)`) and in the UI.
- **Drain:** the game thread drains every frame in its own frame update, registered `eUpdateAlways` so it runs while
  paused and in menus too. At about two records a frame the ring stays near empty. It fills only if the game thread
  stops updating while 47 keeps being skinned.
- **Records logged:** the first 5 records after a tick, then at most one a second.
- **Stale records:** a 47 job that ends after the untick drain can leave records in the ring. They are discarded at
  the next tick, before the `ticked` line.
- **State line:** once a second, and immediately whenever the pause flag, loading stage, player presence, player
  pointer, `+0xC0` or `+0xD0` changes. Each state line is followed by a records line with totals since the last line.
- **Box off:** the frame update is one relaxed atomic load and a return.

### Game-thread reads

- **Each frame while ticked:** game thread id, the `base+0x31977d0` byte, and `m_pEntitySceneContext->m_LoadingStage`.
  The player (`SDK()->GetLocalPlayer()`) is looked up **only while the loading stage is `ScenePlaying` (8)**, so
  nothing is queried mid-load. Then `[player+0xC0]` and `[player+0xD0]` are read from the live `ZHitman5`.
- **Rig check, claim 1** (on tick, and whenever `[player+0xC0]` changes): it uses BoneRead.cpp's NPC chain, applied to
  the player, because `ZHitman5` is a `ZHM5BaseCharacter`. **[INFERRED] for the player.** The chain was established
  and tested on NPCs only. `bonememprobe3`'s BoneProbe.cpp uses the same offsets (parents at `+0x78/+0x80`) and never
  reads the player. The vtable checks at each step make a wrong guess fail safe: the check logs `skipped`.
  1. `player+0x90` → morpheme interface → `-0x88` → both vtables checked.
  2. `+0xE0` → bone data, with its vtable checked.
  3. `+0xB0` → bone count (1 to 400).
  4. `+0x78/+0x80` → parent table, length checked.

  Every read is checked with `VirtualQuery` over the regions it spans (rare, so the cost doesn't matter) and copied
  inside `__try`. It logs the bone data address, the bone count, how many parents are `-1` and at which indices (the
  first 8), other negative parents, out-of-range parents, and parents not before their child.

  The state line then prints `render rig 0x… vs checked bone data 0x… (same/different)`. That shows whether the parent
  table read is the very rig `BuildSkinningMatrices` received. If any step fails, it logs `rig check skipped: <which
  step>` and returns. It does not guess.

## Hot-path cost (measured off-game)

**Method:** `bench.cpp` in the scratchpad, built with the mod's flags (`cl /O2 /Ob1`, RelWithDebInfo).
- It includes the real `SpinProbe.h` (Ring, Record).
- It mirrors `InnerDetour`, `Capture` and `ReadForRecord` line for line, against a fake pose, entity and block.
- It calls through a function pointer to a noinline fake original with seven arguments.
- It is pinned to core 0, at high priority. Each figure is the best of 7 runs of 20 M calls (2 M for the on path).
- Two runs gave the same figures to ±0.6 ns.

| Path | ns per call |
|---|---|
| Direct call to the original (baseline) | 1.6 |
| Through the inner detour, flag off | 2.2 (**+0.6**) |
| Through the inner detour, flag on (`Capture`: thread id, reads, push; plus 1/256 of a drain) | 17.1 (**+15.5**) |
| Ring push + pop pair alone | 12.1 |
| Ring full: failed push + drop count | 6.3 |

- **First tick only:** a one-time freeze for the scan and hook creation, logged as `setup took X ms`. Not measured
  off-game; the user's log will show it.
- **Box ticked:** every skinned entity pays about +0.6 ns in the inner detour, twice, plus about 1 ns in the outer (a
  relaxed load, one compare, a tail jump; not timed separately). 47's job alone pays about 16 ns × 2 a frame.
- **Box off:** the hooks are disabled (the game's original bytes are back), so the cost is zero.
- **Not measured:** cross-core cache effects in the real game (the target atomic and the ring head are shared cache
  lines, written once a frame).

## Self-check

Line numbers are for `SpinProbe.cpp` at `2e872faf` unless marked `.h`.

| Check | Answer | Where |
|---|---|---|
| Null checks on every pointer the render-side code dereferences | **Yes.** `job` checked before `[job]` (206); `[job+0x10]` only after `job` matched (195); `pPose` (130), `m_pTransforms` and `m_nCount > 0` (147), block only when `m_nCount > 0` and non-null (158); `t_Entity` is non-zero by construction before `+0x228/+0x230` (134, 138; set only from a matched non-zero target). All inside `__try` (125). | 124–170, 191–210 |
| No pointer kept across frames except as a compare-only integer | **Yes.** `g_TargetEntity` (atomic, line 83, compared at 206, never dereferenced on the render side); `Record::m_Rig` is a number, only compared on the game thread. `t_Entity` and `t_PrevEntry` live only for one job (scope guard). Game-thread `m_Player` is re-read every frame and dropped. | 83, 191–210, `.h` 22 |
| No allocation, lock, file or log call in the detours and everything they call | **Yes.** The detours and `Capture`: stack POD, `GetCurrentThreadId`, lock-free `TryPush` (CAS only), relaxed atomics. `Logger`, `std::string` and `g_HookMutex` are used only by the game thread, `Stop`, and the one-off first-tick setup in the UI callback (render thread, once, not in a detour; see "Hooks"). | 174–222, `.h` 53–90 |
| The original is called with identical arguments on every path, early-outs included | **Yes.** Outer: `g_OrigOuter(p_Job)` on both paths (198, 210). Inner: all seven slots forwarded on both paths (218, 222); the DLL's disassembly shows both as `jmp r10` with the stack slots untouched. | 198–222 |
| Hooks disabled with the box off | **Yes.** Not created until the first tick; `MH_QueueDisableHook` + `MH_ApplyQueued` on untick and in `Stop`. | 357, 378, 821 |
| No writes to game memory | **Yes, none.** The only writes are to our own statics, `thread_local`s, the ring, and stack records. MinHook writes the two function prologues when enabling and restores them when disabling; that is the hook itself. | — |
| Files touched within scope | **Yes.** `SpinProbe.cpp`/`.h` (new), `AimAssist.cpp` (+3 lines: include, Start, Stop), `Ui.cpp` (+3 lines). No CMake edit needed (glob). | `git diff --stat ready..spinprobe` |

## What the log will answer

Search the log for **`[SpinProbe]`**.

| Claim | Lines to read | Confirmed when |
|---|---|---|
| **C1** player entity is the job's entity, once a frame | `state (…)`: `+0xC0`, `+0xD0`, `equal`, `47 jobs N over F frames` | `equal true`, and N about the same as F while playing. F counts `eUpdateAlways` ticks, which keep running while paused and in menus, so compare N with F only on lines logged during play. N = 0 while ticked and playing is a finding: the filter misses 47. A `changed, linked entity` line should appear on a disguise change only. |
| **C2** at most two calls per job: call 0 current, call 1 previous | `records:` line: `call 0: a (pose==[e+0x228] b)`, `call 1: c (pose==[e+0x230] d, without prev entry e)`, `call 2+: f` | a = b, c = d, e = 0, f = 0 |
| **C3** bone 0 identity-like, the only parent `-1` | `records:` line: `bone 0 read X, identity-like Y`; `record:` lines: rot/pos values; `rig check:` line | Y = X; rot about (0,0,0,±1); pos in metres; `1 with parent -1 at [0]`; and `same` on the state line |
| **C4** tail flag and count | `records:` line: `tail set`, `m_nCount==nBoneCount`; `record:` lines: `m_bHasTail`, `m_nCount` | values reported only; the tail size cannot be checked from outside |
| **C5** thread, pause flag, loading stage | `records:` line: `on game thread g, other thread id t`; `state` lines: `game thread`, `pause flag`, `loading stage` | read the values across play, pause, main menu and loading |

## Not tested

- **Nothing has run in the game.** The patterns, the offsets, the hook behaviour, the pin and the reload path are all
  unverified until the user's log comes back.
- **Behaviour while the game thread is stalled** (loading screens): the ring may fill. That is counted, not harmful.
- **Unload and reload of AimAssist after the probe was ticked** (the pinned-DLL path): not tested.
- **Whether `eUpdateAlways` actually runs** in the main menu and on loading screens: that will show as state lines
  continuing or pausing.
- **What `pBoneRig` points to:** assumed to be the morpheme bone data from the `+0x78/+0x80` reads in the callee. The
  `same/different` field on the state line will tell.

## User test script (offline, single-player)

Agent 0 handles the install. Once AimAssist with the probe is in place:

1. Start HITMAN 3 offline and load any single-player mission (for example Paris from the start). Wait until you can
   move 47.
2. Press **Insert** to open the AimAssist window. Go to the **ESP** tab, open **Advanced**, and tick
   **Spin probe (log only)**. The game may freeze for a moment the first time you tick it. That is the one-time setup
   and expected; it should not happen again. The text next to it should then say "on: logging…". If it says
   "unavailable…", stop and send the log.
3. Press **Insert** to close the window. Play normally for **30 seconds**: walk, run, crouch, turn the camera.
   Nothing should look or feel different. Note any stutter or frame drop, and when.
4. Pause with **Esc**, wait 5 seconds, then resume.
5. From the pause menu, go to the **main menu** (exit the mission), wait 5 seconds, then load the mission again.
   Wait until you can move 47.
6. **Change disguise**: knock out or find a disguise and take it. Play 10 seconds.
7. If it's easy: trigger a short cutscene, or hold your **Instinct** key for a few seconds.
8. **Save** (your quick-save key, or Esc > Save), play 5 seconds, then **load** that save (your quick-load key, or
   Esc > Load), and play 10 seconds.
9. Open the AimAssist window again and untick **Spin probe (log only)**.
10. Close the game normally.
11. Open `C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3\ZHMModLoader.log`. Copy every line containing
    **`[SpinProbe]`**, plus any error lines near the end, and send them. Do this before starting the game again:
    the log is wiped on each launch.

Also say whether anything looked or ran differently at any step, and whether the game crashed at any point.
