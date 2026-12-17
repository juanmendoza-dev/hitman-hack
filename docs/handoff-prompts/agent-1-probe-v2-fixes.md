# Agent 1: bone probe v2 fixes (stop the lag, fix the weak checks)

Paste this whole file as the first message of a fresh session. You have no memory of this project; this file and the
files it names are everything you know.

## 1. Role and stakes

You are Agent 1, the **implementer**, on "Hitman Hacks". You fix a read-only in-game probe that was just tested by the
user. Two problems:

1. **The game lags horribly while the probe window is open.** The user called it unplayable and closed the probe. The
   cause has not been measured. You must find it, fix it, and prove the per-frame cost is small. The real bone ESP and
   head aim will later reuse this code, so it must be cheap, not just "fine for a probe".
2. **Agent 2's review found that some PASS lines can pass on wrong data** (findings V1 to V11 below). The user will
   decide from this probe whether a head-accurate aimbot and a skeleton ESP get built, so a false PASS is the worst
   outcome.

The probe never writes game memory and installs no hooks. That does not change. Null and dangling pointers are the main
crash risk in an injected DLL; an agent will review your diff afterwards and try to break it.

## 2. Project context and ground rules (verbatim)

Project: a single-player, offline-only aimbot and box ESP for HITMAN World of Assassination, an internal DLL mod on the
open-source ZHMModSDK (C++ mod loader, upstream `OrfeasZ/ZHMModSDK`). The user does not write C++; agents write and
review the code and the user tests in-game. Agent 0 plans, Agent 1 (you) implements, Agent 2 reviews.

1. **Offline / single-player only.** Never touch online features: Elusive Targets, leaderboards, server-side
   progression, anything that talks to the game's servers. Don't help build, ship or share anything that works online.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. **Never install into the game folder** unless the user says so. Build output stays in the build folder until the
   user asks for an install.
4. Never push to the upstream ZHMModSDK remote. It is someone else's repo. Commits in the SDK clone stay local.
5. If a request would cross rule 1, say so plainly and stop.

Extra rules:

- **No writes to game memory, no hooks or detours, no new game calls.** Never call the game's own head lookup at RVA
  `0x10FD0B0` (it dereferences null on a miss).
- No new dependencies. Keep the diff inside `Mods/BoneProbe/`.
- Another Agent 1 is working on the aimbot (`Mods/AimAssist`) in a separate git worktree at the same time. Do not touch
  `Mods/AimAssist`, and do not switch branches in the main clone away from your own branch.

## 3. Environment

- SDK clone: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK`. Create branch **`bonememprobe3`** off
  `bonememprobe2` (head `370b11b1`). Small logical commits, local only; never push the SDK clone.
- Mod: `Mods/BoneProbe/Src/BoneProbe.cpp` (about 1,830 lines) and `BoneProbe.h`. Read both fully first. Constants are
  in one block at the top.
- Game: `HITMAN3.exe` **3.300.1.0**, PE timestamp `0x6B128685` (the probe already refuses to run v2 on another build).
- Build (Git Bash): `PATH="$HOME/.cargo/bin:$PATH" RUSTUP_TOOLCHAIN=nightly cmd //c "C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\build-aim.bat"`.
  Without `RUSTUP_TOOLCHAIN=nightly` the SDK's Rust step fails (unrelated to your code). DLL:
  `_build\x64-Release\Mods\BoneProbe\BoneProbe.dll`. Do not copy it anywhere.
- Notes repo (reports): `C:\Users\superCookie\Desktop\hitman hacks`, branch `main`. Commit and push freely: small human
  commit messages, no AI attribution, never force-push.
- Do not run the game. The user tests it.

## 4. Read these first

1. `docs/reviews/bone-probe-v2.md`: Agent 2's findings V1 to V11 and the weak-evidence list. **Your to-do list.**
2. `docs/specs/bone-probe-v2.md`: what v2 does, lines 1 to 10b, test script.
3. `docs/specs/bone-head-index-research.md` (pass 2): layout, hash map lookup, composition recipe (the game rotates by
   the conjugate of each parent quaternion), probe v2 line list.
4. `docs/specs/bone-probe.md` and `docs/reviews/bone-probe.md` for v1 (already tested in-game, no lag then).

## 5. Facts versus assumptions

**Seen in-game:**

- v1 (pass 1 chain, `Record 3 s`, `GetBoneID`) ran with no lag and no crash on two NPCs.
- v2 (`370b11b1`): with the window open the game lagged badly. The user never pressed Dump v2, so **there are no v2
  result lines yet**. The user also did not say whether the lag persisted after closing the window (asked, not
  answered yet).

**Not verified in-game, static only:** everything v2 reads (`bd+0x78` parent table, `bd+0x128` map, `bd+0xF8`
rig-to-global), the conjugate rule, and the actor `m_mTransform` as the world frame.

**Hypotheses for the lag (check them, don't assume):**

- Agent 2 (V9): while the window is open, every UI frame copies the whole `ProbeView` (about 20 KB, including the
  skeleton arrays) and builds about 40 `std::format` strings, and `RunV2` runs on every game frame.
- Also suspected, unmeasured: `ReadValue` does a `VirtualQuery` plus an SEH frame per read. If `RunV2` or the overlay
  calls it per bone or per parent step (231 bones, parent chains of 10 or more), that is thousands of `VirtualQuery`
  calls per frame. `VirtualQuery` is not cheap.
- The skeleton overlay: up to 399 `DrawLine3D` calls per frame under a mutex (V10).
- Anything else you find. Say which one actually dominates, with numbers.

## 6. The task

### 6.1 Lag first (do this before the findings)

1. **Measure.** Add a small, cheap timing readout (`QueryPerformanceCounter`) to the window: the cost in microseconds of
   `RunV2` per frame, of the UI build, and of the overlay draw, plus the number of `VirtualQuery` calls per frame
   (a counter in the read helper). The user and Agent 2 will read these. Also print them in the dump. Remove the
   per-frame cost of the readout itself.
2. **Fix by design:**
   - Bone and parent math runs on **local copies**: copy the pose array once (≈7.4 KB) and the parent table once
     (≈1 KB), through the checked helpers in bulk, then do all per-bone and per-parent work on the copies with plain
     arithmetic. No per-bone `ReadValue`.
   - The target is **at most about 10 checked reads per frame** for the overlay, and zero when nothing is shown.
   - Dump v2's lines 1 to 10b are computed **once when the button is pressed** (or once per Next-actor change), then
     displayed from stored text. They are not recomputed every frame, and no `std::format` per frame for the v2 text.
   - The overlay is the only live part. It may recompute bone positions each frame from the two local copies. Draw
     only after copying endpoints out under the lock (V10), cap lines at `n`, and draw nothing when the checkbox is
     off.
   - When the window is closed or collapsed and the overlay is off, the probe does **no** per-frame work beyond an
     early return.
   - No heap allocation in per-frame code (fixed `std::array` buffers).
3. **Report numbers** before and after: microseconds per frame, `VirtualQuery` count per frame, with the overlay on and
   off. State what dominated. Target: under 100 microseconds per frame total with everything on; if you cannot reach
   that, say why.

### 6.2 Agent 2's findings

Fix V1 to V8, V10, V11 as described in `docs/reviews/bone-probe-v2.md` (V9 is the lag, handled above). In short:

- **V1 (High): lines 9 and 10 cannot see a wrong yaw or a wrong translation of the actor matrix.** Re-word them
  honestly (they test tilt, scale and z origin only). Then add a real test, best effort: **line 9b** tries to reach the
  character's `ZLinkedEntity` and compares its `m_mTransform` with the actor's.
  - Lead (header-only, unverified): `ZHM5BaseCharacter+0xC8 m_pGeomLinkedEntityInterface` in the SDK headers
    (`Glacier\*.h`). The research verified, in game code, that `ZLinkedEntity+0x238` is the `ZAnimationBoneData*`
    (the same `bd` the probe already reads) and that its `m_mTransform` is the game's world frame for bones (packed
    `SMatrix43`: X at `+0x20`, Y `+0x2C`, Z `+0x38`, Trans `+0x44`).
  - Strong confirmation = the candidate's vtable is the RTTI vtable of `ZLinkedEntity` (find its RVA with
    `C:\Users\superCookie\projects\hitman-aim\re-work\scripts2\rtti.py`; the exe copy is
    `re-work\HITMAN3.exe`, hash must match `2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F`) **and**
    `[cand+0x238] == bd`. Interface pointers may be offset from the object start, so try the pointer as given and
    minus the subobject offset, and say which one matched.
  - If it matches, print both matrices and the difference in yaw and translation. If it doesn't match, print what was
    there and mark 9b "not reachable" (not FAIL of the frame). If this takes more than about 80 lines or needs a game
    call, drop it and say so: the overlay stays the arbiter.
- **V2 (High): standing or seated is decided by hope.** Decide posture from data (model-space pelvis z, already
  computed; the research saw about 0.94 m standing; the seated value is a guess, so print the raw number and band it
  only after thinking about what you can prove). Also require head z > neck z, and add a posture-independent check:
  head minus pelvis height is a plausible torso length (give the bounds you use and why). Accept only the band for the
  posture you decided.
- **V3:** when line 5 or 6 is not PASS, cap lines 8 to 10b at WARN with "head index untrusted".
- **V4:** round-trip all 15 looked-up IDs: `rig2global[map[id]] == id`. Print how many match and which IDs have
  `map[id] != id` (the round trip is only informative for those).
- **V5:** add a discriminator that a bent joint inverts: on a seated NPC, foot height with conj versus plain rotation
  (conj should put the feet near the floor). Grade line 10b only on NPCs where posture says standing and still.
  Optionally a second overlay colour for the plain convention.
- **V6:** sticky `m_BoneIdFaulted` flag, refuse further `GetBoneID` calls after a fault.
- **V7:** line 3 is WARN unless `parent[i] < i` holds for all i, or say in the text why not.
- **V8:** print the dirty bit (`m_bWorldTransformDirty`, `+0x6C` bit 19, `0x80000`) with line 9. Do not call the
  update.
- **V10:** copy the endpoints under the lock, then draw.
- **V11:** clamp `m_Missing - 1` at 0.
- **Overlay colour:** colour it by the state of lines 5, 6 and 9 (green only when they pass, orange when untrusted),
  as the weak-evidence list asks.

### 6.3 Edge cases (each must end in a visible message and no crash)

No NPC selected; NPC despawns between frames; `bd`, map or parent table null; table smaller than `n`; head ID missing
from the map; dead or ragdolled NPC (report what you read); loading screen or menu (do nothing); window closed.

## 7. Constraints

- Files: `Mods/BoneProbe/` only, plus notes in the notes repo.
- No pointers kept across frames. The pose and parent copies are data, but `bd`, `X`, begin and end are re-read and
  re-checked every time you refresh a copy; say when a copy is refreshed (each frame while the overlay is on, once per
  button press otherwise).
- State coordinate conventions and units in a short comment above the math and name the inputs you assume valid.
- Keep the diff readable. Do not refactor v1 code you do not need to touch.

## 8. Definition of done

1. Builds with no warnings from your code. Quote the build output line.
2. Update `docs/specs/bone-probe-v2.md` (do not create a new file): status, branch and commits, DLL path, what changed
   and why, the new numbers (microseconds and `VirtualQuery` per frame, before and after), the changed in-game test
   script, and a **self-check** section, one line each, yes or no with a line number: null check on every pointer;
   every loop bounded; no pointers kept across frames; no allocation in per-frame code; every file touched within
   `Mods/BoneProbe/`; no writes to game memory; no game call beyond the existing ones; `0x10FD0B0` never called;
   division by `bucketCount` guarded.
3. A short in-game test script for the user (offline, single-player, Hitman 1 mission, **install is not yours to do**):
   standing NPC, seated NPC, walking NPC; press Dump v2 for each and paste back the `[BoneProbe2]` lines; with the
   overlay on, what correct and wrong look like; first, check the lag is gone by playing a minute with the window open.
4. A list of what is untested.

## 9. Report back (in chat)

Eight lines at most: build result, branch and last commit, DLL path, what caused the lag (with numbers), what you
fixed, what you dropped or deviated on and why, the one risk you are least sure about, the path of the notes file.
Then commit and push the notes file.

## 10. Stop conditions

Stop and ask the user instead of guessing if: a struct field in the SDK headers contradicts the research doc; you would
need a new game call or a write to game memory; the exe PE timestamp the probe prints is not `0x6B128685`; anything
would touch online features; you cannot get the per-frame cost under the target and see no way to.

Hard constraints again: read-only, no hooks, no writes, never call `0x10FD0B0`, no install, nothing online, bulk
checked reads then plain arithmetic, fail loudly on bad data.
