# Agent 1: head-bone aim (aim at the real head bone of every NPC, with a safe fallback)

Paste this whole file as the first message of a fresh session. You have no memory of this project; this file and the
files it names are everything you know.

## 1. Role and stakes

You are Agent 1, the **implementer**, on "Hitman Hacks". You make the aimbot (`Mods/AimAssist`) aim at the **real head
bone** of each NPC instead of the fixed "foot + 1.65 m" guess. The data path was found by static analysis and then
**confirmed in-game by the user** with a read-only probe (`Mods/BoneProbe`): the user saw the skeleton overlay line up
with the nearest NPC. You port a small, hardened subset of that read path into `AimAssist`, for **every candidate NPC**,
and feed the head point into the existing target selection and closed loop.

Why it matters, from the user's in-game test (2026-12-17):

- On a **seated NPC** the "x" sits a bit above the head (foot + 1.65 m is too high for seated, crouched and lying NPCs).
- When NPCs **move**, the aim misses the head slightly. NPCs also lean their heads forward during animations, which a
  fixed offset cannot follow. (A separate change, branch `aimtune`, already adds target switching and lead. It is
  built, awaiting review, not installed.)
- The user calls this the most severe problem of the project.

A wrong head point is worse than the old one: the aimbot would aim at the wrong place with full confidence and the
crash risk of reading another thread's memory is real. So: **every bone read is checked, every result sanity-tested,
and any failure falls back to the old foot + head-height point for that target** with a visible reason. An agent will
review your diff afterwards and try to break it.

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

- **Reads only.** No writes to game memory, no new hooks or detours, no new game calls. The bone path is plain memory
  reads through checked helpers. **Never call the game's own head lookup at RVA `0x10FD0B0`** (it dereferences null on
  a miss). Do not call `GetBoneID` at all in `AimAssist`: the head's global bone ID is the constant **7**
  (verified in-game: `GetBoneID("head") = 7`).
- No new dependencies. Keep the diff inside `Mods/AimAssist/` (plus notes).
- **Do not use the `gwt` helper** and never run `git push` inside the SDK clone: its `origin` is the upstream repo.

## 3. Environment

- Create your own git worktree and branch off `aimtune` (head `8ee256b1` when this prompt was written; run
  `git log aimtune` first and base on whatever is there):

  ```
  git -C C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-aimtune worktree add -b headbone C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone aimtune
  ```

  Do not switch branches in `ZHMModSDK` (main clone, in use by the probe) or `ZHMModSDK-aimtune` (the tracking build,
  being reviewed). Commit in small logical steps, local only.
- **Disk:** C: had about 25 GB free on 2026-12-17 and a full build in a new worktree takes about 5 GB. Check free
  space first. If it is under 15 GB, stop and tell the user.
- Build in the worktree (Git Bash):
  `PATH="$HOME/.cargo/bin:$PATH" RUSTUP_TOOLCHAIN=nightly cmd //c "C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone\build-aim.bat"`.
  Without `RUSTUP_TOOLCHAIN=nightly` the SDK's Rust step fails (unrelated to your code). The first build is a full
  one (slow). DLL: `_build\x64-Release\Mods\AimAssist\AimAssist.dll` in the worktree. Do not copy it anywhere.
- Game: `HITMAN3.exe` **3.300.1.0**, PE timestamp `0x6B128685`, SHA-256
  `2856380E426639AF0F3326140CC8081CD08B943FFAB002FED2F5AEF0FDF24F8F`.
- Notes repo (reports): `C:\Users\superCookie\Desktop\hitman hacks`, branch `main`. Commit and push freely: small human
  commit messages, no AI attribution, never force-push.
- Do not run the game. The user tests it.

## 4. Read these first

1. `docs/specs/bone-head-index-research.md` (pass 2): the layout table (section 2), head index procedure (3),
   composition recipe (4: the game rotates by the **conjugate** of each parent quaternion). Source of truth for the maths.
2. `docs/specs/bone-probe-v2.md` and `Mods/BoneProbe/Src/BoneProbe.cpp` **on branch `bonememprobe3` in the main clone**
   `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK` (read only; do not check anything out there, use `git show
   bonememprobe3:Mods/BoneProbe/Src/BoneProbe.cpp`). The final probe code is the working reference: the cheap page
   check, `ReadValue` / `CopyBytes`, the vtable checks, the busy and torn guard on the pose copy, the map lookup
   (`RigIndexOf`), the parent walk, the conjugate rotation, and the posture and sanity checks. Port the minimum you
   need.
3. `docs/reviews/bone-probe-v2.md` (Agent 2's findings on the probe, V1 to V11) and the lag story: the first v2 made
   about 90 `VirtualQuery` calls per frame and the game became unplayable, which is why the final probe uses a cheap
   page check. **Do not call `VirtualQuery` per read. Do not read per bone.** Copy in bulk, then plain arithmetic.
4. `docs/specs/aimbot.md`, `docs/reviews/aimbot-impl.md` (sections 2, 5, 13, 14: the aimbot design, stops, hard lock,
   fight tracking) and `docs/reviews/aimbot.md`. Do not regress anything there.

## 5. Verified facts versus assumptions

**Seen working in-game (user, 2026-12-17, game 3.300.1.0):**

- The chain from actor to each NPC's live bone array: actor `+0x90` is the IMorphemeEntity interface, entity =
  iface `-0x88`, bone data `bd = [ent+0xE0]`, network `[ent+0x150]`, `X = [net+0x18]`, array begin `X+0x110`, end
  `X+0x118`, busy flag `X+0x10C`, 32-byte entries, 231 bones on the two NPCs tested. Live, per NPC.
- `GetBoneID("head")` = 7.
- The probe's **skeleton overlay lines up with the nearest NPC** (the user: "the skeleton works now"). It used the head
  index from the per-rig hash map, the parent table and the conjugate rule, in the **actor's** `m_mTransform` frame.
  So the frame and the convention are right at least for that NPC. The user did not send the Dump v2 lines, so the
  individual PASS lines and the head height numbers are not recorded. The overlay only worked for the **selected**
  (nearest) NPC because the probe only reads that one.
- Probe line 9b (reaching `ZLinkedEntity` through `actor+0xD0`): result unknown.

**Static analysis only (probably right because of the overlay, but not each checked in-game):** the parent table at
`bd+0x78/+0x80` (walk stops at `parent <= 0`), the map at `bd+0x128` (layout and FNV-1a hash in the research doc), the
rig-to-global array at `bd+0xF8` as a cross-check.

**Assumptions to treat as unverified:**

- The "head" bone is a joint near the base of the skull or top of the neck, not the centre of the head. Aiming exactly
  at it may land low. The aim point therefore needs an adjustable upward offset (section 6.3), and its default is a
  guess to be tuned in-game.
- The pose buffer is written by another thread and may be a frame ahead of or behind the entity transform. For a
  walking NPC that is at most a few centimetres.
- Some NPC rigs behave oddly (Agent 1's last probe commit mentions an "identity rig" that caps the overlay and "needs
  another outfit"). Line 6 of the probe (`rig2global[map[7]] == 7`) is weak when `map[7] == 7`. So **you cannot rely on
  one check**; use several independent sanity tests (section 6.2).
- NPCs far away or culled may have stale or empty bone data.

## 6. The task

### 6.1 A small bone-read module inside `AimAssist`

Create `Mods/AimAssist/Src/BoneRead.h` and `.cpp` (new files in the existing mod; no new dependency) with one entry
point, roughly:

```
// Returns true and fills p_HeadWorld only if every check passed. Never throws, never crashes on bad memory.
bool TryGetHeadBone(uintptr_t p_Actor, const <actor world matrix> & p_W, SVector3& p_HeadWorld, BoneFail& p_Why);
```

The exact signature is yours. Requirements:

- **Build gate:** at startup (once) read the exe's PE timestamp through a safe read and require `0x6B128685`. On any
  other build, `TryGetHeadBone` always returns false with reason `wrong build` (a game update must never crash the
  aimbot; it just falls back).
- **Per call, per NPC:** (a) the vtable checks from the chain (`IMorphemeEntity` `0x1F3EBB8`, `ZMorphemeEntity`
  `0x1F3EC80`, `ZMorphemeNetworkInstance` `0x1F37370`, `ZAnimationBoneData` `0x1F12268`; RVAs relative to the module
  base); (b) bone count `n = [bd+0xB0]`, `20 <= n <= 400` and equal to the network array count; (c) the pose copied in
  **one** bulk `CopyBytes` into a fixed buffer with the **busy flag and torn guard** exactly as the probe does (drop the
  result if busy or if `X`, flag, begin or end changed after the copy); (d) the parent table copied in one bulk read
  into a fixed `int32` buffer (at least `n` entries); (e) the head index from the per-rig hash map with the **head
  global ID 7** (checked reads, capped chain, divisor guard, the probe's `RigIndexOf`); (f) the parent walk **on the
  local copies only**, stop at `parent <= 0`, cap at `n` steps, bounds-check every index; (g) the conjugate rotation
  as in section 4 of the research doc; (h) the model-space head point to world with the actor's `m_mTransform`
  (row-vector convention exactly as the probe: `x*XAxis + y*YAxis + z*ZAxis + Trans`).
- **No `VirtualQuery` per read; use the probe's cheap page check.** At most about 6 checked reads and 2 bulk copies per
  NPC per call. No heap allocation. All buffers fixed size. No pointer survives the call.
- **Sanity tests that must all pass, or the result is rejected:**
  1. All values finite, `|model-space head| < 10`.
  2. The parent chain from the head reaches the pelvis (global ID 1 through the same map) within `n` steps. The
     pelvis lookup also must succeed.
  3. Head is above the pelvis in model space (`head.z > pelvis.z`) and the head-minus-pelvis height is a plausible torso
     length. Decide the bounds from the probe's own numbers and say what they are and why (the probe's dump and the
     research doc say about 0.94 m pelvis height standing and a chain of about 0.6 m from pelvis to head; the seated
     and lying values are not recorded, so keep the bounds wide enough for them and say it is a guess).
  4. The world head is within a plausible box around the actor's foot: horizontal distance under about 1.2 m, height
     above the foot between about 0.2 m and 2.2 m. (Lying, crouched and seated NPCs must pass; a bone array that is
     garbage or in another coordinate space must not.)
  5. Not an identity or all-equal rig: the head must not equal the pelvis position, and not every bone may be at the
     origin.
- A rejected or failed read returns a **reason code** (wrong build, null pointer, vtable mismatch, count mismatch,
  busy, torn, table too small, head ID missing, chain does not reach pelvis, implausible height, implausible offset,
  not finite, fault). Count each reason per press for the status line and dump.
- Wrap the whole function in `__try/__except` as the probe does, plus a counter for faults.

### 6.2 Where it plugs in

`HeadPosition(foot, headHeight)` (`AimAssist.cpp` about line 923; used at about lines 946, 956, 3513, 3690, 3694) is the
one swappable function. Read all call sites before changing anything.

- **Targets:** use the bone head when `TryGetHeadBone` succeeds; otherwise `foot + (0, 0, headHeight)` as today. The
  player's own head (the `PlayerFoot` calls) is **not** an NPC bone: leave those on the old path.
- **Per-frame cost control.** Candidate scanning runs over up to 500 actors, and a crowd may have 10 to 40 in range. Do a
  **cheap prefilter first** on the foot-based point (distance cap, and a wide cone, wider than the FOV slider so a bone
  head that is 0.5 m off still gets considered) and only then call `TryGetHeadBone`, for at most **16 candidates per
  frame** (the closest to the crosshair first). The **locked target is read every frame**. Report the number of bone
  reads per frame and microseconds per frame (the aimbot window already has a cost readout from the tracking build; keep
  it working) with 10 and 30 NPCs in the scratch model.
- **Smoothness:** if a locked target's bone read fails for one or two frames (busy, torn), reuse its last good head
  point for at most 3 frames, then fall back to foot + head height, so one dropped frame never makes the crosshair jump
  by half a metre. The last good point is data only; no pointers. Mark the status "bone (held)" or "fallback".
- **Lead:** the tracking build estimates velocity from the locked target's **foot**. Decide, with your scratch model,
  whether to switch the estimate to the bone head point or keep the foot (the head can lean while the root does not;
  a noisy head velocity may make jitter worse). Keep what the numbers support, and say the numbers.
- **Selection:** the angle to the head used for target choice and for the FOV cone now uses the bone head where
  available. Keep the "lock on press" rules, the cone and range caps, the stops and the auto-switch behaviour unchanged.

### 6.3 Controls and status

In the existing AIMBOT window:

- Tickbox **"Use head bone"** (default **on**, not saved as on across sessions). Off means exactly the old behaviour.
- Slider **"Aim offset up (m)"** from -0.05 to +0.20, default **0.06** (a guess: the head joint is probably below the
  visual centre of the head; the user tunes it in-game), applied along world up to the bone head point only. State it as
  a guess in the window text.
- Status for the locked target: **source** (bone, bone held, fallback with the reason), head height above its foot, and
  how many of the last N reads fell back. The dump gets the fallback reason counters and the numbers above.
- The marker "x" on the locked target's head point stays and follows the new point.

### 6.4 Edge cases (each must end in a visible state and no crash)

Wrong game build; NPC despawns between frames; `bd`, map, parent table or pose null; parent table smaller than `n`;
head ID missing from the map; bone array busy or torn every frame; a seated, crouched, lying, ragdolled, knocked-out
or dead NPC (dead ones are not candidates; the others must read plausibly or fall back); a far or culled NPC with stale
data; an NPC in a cutscene or a different outfit (rig differs: the map lookup handles it, the sanity tests catch the
rest); an identity rig; a candidate list where all reads fail (everything falls back and the aimbot behaves exactly as
before); loading screen or menu (the aimbot already does nothing).

## 7. Constraints

- Files: `Mods/AimAssist/` only, plus notes. Do not touch `Mods/BoneProbe` or the SDK core or `Glacier` headers.
- No pointers kept across frames. No heap allocation in per-frame code. All loops bounded. Null check on every pointer.
  A finite-number check on every value that feeds the maths. No writes to game memory.
- State coordinate conventions and units in a short comment above the maths and name the inputs you assume valid.
- Keep the diff readable. Do not refactor code you do not need to touch. Do not duplicate probe code beyond what the
  module needs; the probe is a throw-away test tool and may be deleted later.

## 8. Definition of done

1. Builds with no warnings from your code. Quote the `BUILD OK` line. The DLL imports only `ZHMModSDK.dll` and
   `kernel32.dll` as before (check with `dumpbin /imports`).
2. A new section **15. Head bone** in `docs/reviews/aimbot-impl.md`: what was ported and why, the chain and checks,
   the sanity bounds with reasons, how the fallback and the held frames work, every call site changed, the cost per
   frame (bone reads per frame, microseconds, with 10 and 30 NPCs in the model), a **self-check** (null check on every
   pointer; loops bounded; no pointers kept across frames; no allocation in per-frame code; files touched within
   scope; no writes to game memory; no new game calls; `0x10FD0B0` never called; division by `bucketCount` guarded),
   deviations, what is untested, and the one thing you are least sure about.
3. A short in-game test script for the user (offline, single-player, Hitman 1 mission, **install is not yours to do**):
   a standing NPC (the "x" on the head, compare Head bone on and off); the **seated NPC** the user mentioned (does the
   "x" now sit on the head, and tune the offset slider); a walking NPC; a crouched or lying one if the user can; a
   group of 3 to 5; flip the tickbox mid-lock; what the status and dump should show; what to paste back. Include a
   first step that checks the fps stays good with the window open.
4. A list of what is untested.

## 9. Report back (in chat)

Eight lines at most: build result, branch and last commit, DLL path, what you ported and plugged in, the sanity
bounds you chose, what you left out or deviated on and why, the one risk you are least sure about, the path of the
notes section. Then commit and push the notes.

## 10. Stop conditions

Stop and ask the user instead of guessing if: free space on C: is under 15 GB; the research doc and the probe code
disagree on an offset or a convention; you would need a new game call, a hook or a write to game memory; a candidate
read can only be made safe with a per-read `VirtualQuery` (that is the lag you must not bring back); the PE timestamp
or hash differs; anything would touch online features.

Hard constraints again: offline only, reads only, no `VirtualQuery` per read, never call `0x10FD0B0`, every failure
falls back to the old head point, bounded loops and null checks, do not touch the other worktrees or the main clone,
never push the SDK clone, no install.
