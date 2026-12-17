**Verdict: OK** (conditional). The chain check is read-only, every chain read is behind a VirtualQuery check and SEH, and the offsets match the spec and the exe. The only real risk is a fault inside `GetBoneID`. If that happens, the game's lock stays held.

# Bone probe review (Agent 2)

Diff `4827dc27..292cfced` on `bonememprobe`, SDK clone `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`.
It touches only the 4 files listed in the brief. I read the code myself and did not rely on `docs/specs/bone-probe.md`.
Nothing was built or run.

## Safe to install for the in-game test as-is?

**Yes**, with one condition:

- If the window ever shows `head ID: fault in GetBoneID`, quit the game right away. Do not load another mission.
  The registry lock may still be held, and the next thread that takes it would hang (see B1).
- If you want zero risk, skip "Resolve head ID" until B1 to B3 are fixed. The chain check, Record 3 s and Dump to
  log do not depend on it.

## Findings

| ID | Sev | Where | Failure scenario | Suggested fix |
|---|---|---|---|---|
| B1 | Medium | `BoneProbe.cpp:239-248`, `:694` | GetBoneID runs `EnterCriticalSection(reg+8)`, then a map lookup (`call 0xE76760`), then `LeaveCriticalSection` (bytes read from the exe). If the lookup faults, `__except` swallows the fault with the critical section still owned by the game thread. The game thread can re-enter (the lock is recursive), so play goes on. Any other thread that later calls GetBoneID or RegisterBone blocks forever, which most likely shows up as a hang on the next load. The UI only says "fault in GetBoneID", so the user carries on. | On a fault, set the status to "fault in GetBoneID: lock may be held, quit the game now" and log it. Leave the lock alone (unlocking it ourselves would be a write). |
| B2 | Low | `BoneProbe.cpp:692-693` | The junk-name call runs even when the head call faulted. It goes back into a function already known to fault, possibly with the lock held. | Only make the second call when `m_HeadCalled` is true. |
| B3 | Low | `BoneProbe.cpp:682` | `IsReadable(base+0x316C5E0, 0x60)` is nearly a no-op: the registry is in `.data`, which is always mapped. It does not prove the registry is initialized. If the CS were zeroed or garbage, EnterCriticalSection could crash or hang. Unlikely in play mode, because the registry is filled at startup. | Read-only pre-checks before the call: LockCount `[reg+0x10]` == -1, OwningThread `[reg+0x18]` == 0, map pointer `[reg+0x58]` != 0. Refuse otherwise. |
| B4 | Low | `BoneProbe.cpp:447`, `:678` | The prologue bytes gate the function but not the registry RVA. A build where GetBoneID's bytes and RVA are unchanged but `.data` moved would pass the check and lock a wrong address. Very unlikely. | Also refuse unless the PE timestamp equals `0x6B128685` (read from the 3.300.1.0 exe copy). `m_PeTimestamp` is already read. |
| B5 | Low | `BoneProbe.cpp:704-710` | `m_ResolveRequested` stays set when OnFrameUpdate is not running (window closed before the next play-mode tick, pause menu, loading). The call then fires later, at a moment the user did not pick. Harmless today, but surprising. | Clear the flag when the window closes, or ignore requests older than about 1 s. |
| B6 | Low | `BoneProbe.cpp:207-216` | The torn-read guard re-checks the flag and begin/end after the copy. It cannot see a write that starts and ends between the two reads (0 → 1 → 0, same buffer): there is no sequence counter. So the torn count is a lower bound, and a "good" frame can mix two poses. Data only: no crash. | Say "lower bound" next to the torn count, or copy twice and compare. Not needed for this test. |
| B7 | Low | `BoneProbe.cpp:465-506` | `QueryInterface`, `IsAlive`, `GetCurrentCamera` and the camera/spatial transform reads run outside SEH. A stale entity left in `m_activatedActors` would crash. Accepted, see the IsAlive answer below. | None for this test. |

No Critical or High findings.

## IsAlive / calls outside the safe helper (item 3)

**Yes, leaving them outside the helper is acceptable.**

- They run only in the `eUpdatePlayMode` frame callback on the game thread. That callback does not tick on loading
  screens or menus.
- The actor count is capped at `min(size, 500)`.
- `QueryInterface` checks for a null entity and a null type.
- This is the same per-frame walk (QueryInterface, IsAlive, GetCurrentCamera over `m_activatedActors`) that the
  box ESP and the aimbot do. Both ran in-game on 2026-12-16 (`box-esp-impl.md`, In-game results), and `IsAlive` on
  corpses was confirmed there.
- Wrapping them in `__try` would hide a crash while leaving whatever state the game was in, the same problem as B1.

## Checked and fine

- **Offsets vs spec (§2, §4, §6):** all 16 constants match, including the 24 anchor bytes for GetBoneID.
- **Exe spot-checks (SHA-256 matches `2856380E…4F8F`):**
  - The GetBoneID bytes at `0xE71000` match.
  - Vtable `0x1F3EBB8` → `ZMorphemeEntity` (COL offset 0x88).
  - Vtable `0x1F3EC80` → `ZMorphemeEntity` (COL offset 0).
  - Vtable `0x1F37370` → `ZMorphemeNetworkInstance`.
  - Vtable `0x1F12268` → `ZAnimationBoneData`.
  - The registry `0x316C5E0` is in `.data`.
  - `0x50F71A` is `lea rcx,[0x316C5E0]` with `rdx = &member+0x28`, so the second argument is a `ZString*`. That
    matches the call.
- **SDK layout:** `ZHM5BaseCharacter` is the first base of `ZActor`, so offset 0. `m_pMorphemeEntity` is at 0x88,
  so the entity ref is at 0x88 and the interface pointer at 0x90. This is header-only, as stated. Steps 1 and 2
  check vtables, so a wrong offset gives a FAIL, not a crash.
- **GetBoneID call:**
  - The byte check really gates the call.
  - It runs on the game thread only, at most once per frame per press (atomic exchange). It is not re-entrant.
  - The x64 ABI is fine.
  - The `ZString(string_view)` objects carry the 0x80000000 static flag, so `~ZString` frees nothing. They stay
    alive across both calls and point at literals.
  - GetBoneID only looks the name up and returns -1 on a miss. It does not insert, so the junk name does not change
    the registry.
- **Read helper:**
  - The `IsReadable` region walk handles reads that span regions.
  - The address overflow check is correct.
  - The 64 KB cap is fine (the largest read is 12,800 bytes).
  - `PAGE_GUARD`, `PAGE_NOACCESS` and `PAGE_NOCACHE` are rejected.
  - `MEM_COMMIT` is required.
  - `ReadValue` checks alignment.
  - A region freed between VirtualQuery and memcpy faults inside `RunChain`'s `__try`. `RunChainSteps` holds plain
    data only.
- **Step 7/8 bounds:**
  - `end > begin`, `%32`, and 20 ≤ n ≤ 400 all hold.
  - The copy is exactly n×32 bytes into a 400-entry array. Index n is never read.
  - The sample indices 0, 1, 7 and n-1 are below n.
  - A FAULT at step 8 after the copy keeps `m_Count` valid for display.
- **Selection:**
  - The actor pointer is matched against the freshly collected array every frame.
  - `m_Entity` is never dereferenced.
  - Chain reads of the selected actor go only through `ReadValue`.
  - Address reuse (ABA) by a new actor is harmless, because the reads are checked.
- **Record 3 s:**
  - The index is incremented, then the recording stops at 400, so it never indexes 400.
  - The indices {1, 7, n/2} are below n.
  - It stops on "actor gone" or a count change.
  - It keeps running while the window is closed and ends on time.
- **Threading:**
  - The game thread writes `m_View` under `m_ViewMutex`. The render thread copies it under the same lock, and
    DumpToLog works on that copy.
  - The flags and the base address are atomics. No pointers are shared across threads apart from string literals.
  - Per-frame cost with the window open: a 12.8 KB zero, a copy into the view, and about 15 VirtualQuery calls.
    No game-thread heap allocation after warm-up (the candidates vector keeps its capacity).
  - Nothing runs when the window is closed and nothing is recording.
- **Writes and hooks (item 5):**
  - No writes to game memory by the probe itself. No memset, VirtualProtect, WriteProcessMemory or pointer stores.
  - No hooks or detours. `RegisterFrameUpdate` is the SDK's normal frame callback, and it is unregistered in the
    destructor.
  - The only game-state change is indirect: GetBoneID enters and leaves the registry's critical section, by design.
- **Ground rules:**
  - Nothing online and no network use.
  - The root `CMakeLists.txt` install loop would copy BoneProbe to `${GAME_INSTALL_PATH}/Retail/mods` on
    `cmake --install`. `GAME_INSTALL_PATH` is empty in `_build/x64-Release/CMakeCache.txt`, so nothing goes into
    the game folder unless that is set and install is run.
