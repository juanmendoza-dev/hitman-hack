# Skeleton ESP: implementation notes

Date: 2026-12-18. Prompt: `docs/handoff-prompts/agent-1-skeleton-esp.md`. This is "section 17" of the prompt, kept in its
own file so that it can't conflict with the sibling agent's edits to `aimbot-impl.md`.

SDK worktree: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-aimtune`, branch `espskel` off `headbone` (`98b194cb`).

- **Commits** `98b194cb..8274f737`: 4 commits, all signed (`%G?` = `G`), local only. Not pushed, not installed.
  - `402d59e3`: bone read. The shared load step, `TryGetSkeleton`, `PlaceSkeleton`.
  - `a5ce347b`: the skeleton ESP pass (`SkeletonEsp.h/.cpp`).
  - `475f1fda`: the hook-up in `AimAssist.cpp/.h`: controls, drawing, readout, dump.
  - `8274f737`: the window's fail counts drawn as one line per reason, so nothing is formatted every frame.
- **Build:** `BUILD OK`, no `warning C` in the log. The off-game harness builds `BoneRead.cpp` and `SkeletonEsp.cpp` at `/W4`
  with no warnings.
- **DLL:** `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-aimtune\_build\x64-Release\Mods\AimAssist\AimAssist.dll`.
- **Imports** (`dumpbin /imports`): `ZHMModSDK.dll` and `kernel32.dll` only. It lists `kernel32.dll` and `KERNEL32.dll`
  separately, the same as the `headbone` build.
- **Files touched** (`git diff headbone --stat`), all under `Mods/AimAssist/Src/`:

  | File | Change |
  |---|---|
  | `AimAssist.cpp` | +316 |
  | `AimAssist.h` | +19 |
  | `BoneRead.cpp` | +341 / −24 |
  | `BoneRead.h` | +89 |
  | `SkeletonEsp.cpp` | new, 210 lines |
  | `SkeletonEsp.h` | new, 91 lines |

  The aimbot code was not touched.
- **C: free space:** 17 GB at the start and after the build.
- Nothing ran in the game.

**Off-game evidence**, in this repo under `tools/headbone/`:

- `bone_read_test.cpp` now includes `skeleton_tests.inc`.
- `build_test.bat` also compiles `SkeletonEsp.cpp`.
- Output: `bone_read_test_output.txt`, **287 checks passed, 0 failed**.

## 1. Joint set, checked against the research

IDs come from `docs/specs/bone-data-research.md` table A (= the SDK's `BoneId_Enum`, diffed by script in pass 1). Pass 2
(`bone-head-index-research.md` section 3) lists the same IDs for a skeleton. The code and the docs agree, so the stop
condition did not apply.

| Joint | Global ID | Note |
|---|---|---|
| pelvis | 1 | from the head read's own lookup |
| chest | 4 (spine2), else 3 (spine1) | the prompt's "use 4 as chest" |
| neck | 5 (neck), else 6 (neck1) | the prompt's "5 or 6"; pass 2 lists 5 |
| head | 7 | from the head read's own lookup |
| l/r upperarm | 25 / 50 | |
| l/r forearm | 29 / 54 | |
| l/r hand | 33 / 58 | |
| l/r thigh | 8 / 16 | |
| l/r calf | 12 / 20 | |
| l/r foot | 13 / 21 | |

- The second ID is tried only when the first is not in the map.
- The table is `c_JointIds` at `BoneRead.cpp:91`, with a `static_assert` that it covers every joint but pelvis and head.

**Lines drawn** (15, `c_SkeletonLines` in `AimAssist.cpp`, just above `:2164`):

- head–neck–chest–pelvis;
- chest to each upperarm, then upperarm–forearm–hand;
- pelvis to each thigh, then thigh–calf–foot.

A line with a missing joint is skipped. With the neck missing, the head is drawn unconnected.

## 2. The shared load step

`BoneReader::Read` (the head read) was split into three steps. Both reads use them:

| Step | Where | What |
|---|---|---|
| `Load(actor)` | `BoneRead.cpp:462` | Build gate, actor → entity → bd / network → X, the four vtables, busy flag, count, one bulk pose copy, one bulk parent copy, map header. Moved out of `Read` unchanged, apart from saving its addresses in `m_Rig` |
| `CheckTorso` | `:590` | Head and pelvis lookups, parent walks, radius, identity and torso tests. Moved unchanged |
| `CheckStillWhole` | `:656` | The probe's after-check: `[net+0x18]` still X, busy not 1, begin and end unchanged. Moved unchanged |
| `PlaceHead` | `:257` | The head's world tests: matrix finite, head finite, box around the foot. Moved unchanged |

- `Read` (`:670`) is now `Load`, `CheckTorso`, `PlaceHead`, the head-chain re-read, then `CheckStillWhole`. That is the
  same order, with the same reasons.
- **Regression proof:** the old harness cases, rerun against the new code, give identical output: every reason, every
  head position (err 0), and the same cost fingerprint per read (26.0 copies, 9.0 page queries, 0 `VirtualQuery`).

**Reading the pose once when a frame needs both:**

- The aimbot can't be changed, so the reuse is a memo inside `BoneReader`.
- After a **good** head read, `TryGetHeadBone` notes the actor and the frame (`BeginFrame` bumps a serial).
- Every `Load` clears the note, because the buffers then hold another actor.
- `TryGetSkeleton` skips `Load` when the note names the same actor in the same frame.
- The head read always loads fresh, so its behaviour cannot drift.
- The ESP pass reads that actor first (`ReusableActor()`). The aimbot's locked target therefore costs no second pose copy.
- A reused copy is older than the call, so a game write since then reads as torn. In that case one fresh read decides
  (`TryGetSkeleton`, `:861`).

Harness results:

| Case | Pose copies |
|---|---|
| head read, then skeleton read, same actor and frame | 1, and 0 new page queries |
| head a, head b, skeleton a | 3 (no reuse) |
| head read last frame, skeleton read now | 1 (fresh copy) |
| pose written between the head and skeleton reads | 2 (reused, torn, read again); the result matches the new pose |

## 3. `TryGetSkeleton`: checks and sanity bounds

`ReadSkeleton` at `BoneRead.cpp:743`, inside `ReadSkeletonGuarded` (`__try` at `:853`). In order:

1. `Load`, or the reused pose (section 2). Every `Load` reason applies: wrong build, null pointer, unreadable,
   vtable mismatch, busy, count mismatch, parent table too small, map bad.
2. `CheckTorso`: the head read's own tests. Head and pelvis IDs present, chains sane, the head's chain passes the pelvis,
   model radius under 10 m, not an identity rig, head no more than 0.10 m below the pelvis, torso 0.40 to 0.90 m. So a
   figure is never drawn on a rig the aimbot would reject.
3. **The other 14 joints.** Each one goes through the checked map lookup (FNV-1a, chain at most 64 steps, value in
   `1..n-1`), then the same parent walk on the local copies (`IsSaneEntry` on every bone, at most n steps). The rules
   differ by result:

   | Lookup or walk result | Effect | Why |
   |---|---|---|
   | ID not in the map | the joint is left out | the prompt: skip its line, don't fail the figure |
   | Bad bone or non-finite value on its chain | the joint is left out | a dropped joint can't draw garbage, and the rest of the figure stands |
   | `MapBad` or `Unreadable` | the whole figure fails | the map itself is broken |
   | No chest from 4 or 3 | `chest ID missing` | arms and spine hang on it |

4. **Model-space figure tests:**

   | Test | Bound | Why |
   |---|---|---|
   | Every joint to the pelvis | ≤ 2.5 m, else `joint over 2.5 m out` | The prompt's bound. A hand at full reach is about 1.3 m from the pelvis, a foot about 1 m |
   | Head to the farther foot, 3D (if a foot is present) | 0.5 to 2.4 m, else `head to foot not a body length` | 3D, not height, so a lying NPC passes. Harness values: standing 1.48, seated 1.12, lying 1.51. Crouched is about 0.8 (estimated). The bounds are guesses with margin |
   | Head above the pelvis, not identity | from `CheckTorso` | — |

5. **`PlaceSkeleton`** (`:885`), the world tests:
   - the matrix must be finite;
   - the head must pass the head read's own world box (`PlaceHead`: horizontal under 1.2 m, 0.05 to 2.2 m above the foot);
   - every joint must be finite, within 2.5 m of the actor's foot (`m_mTransform.Trans`), else `joint over 2.5 m out`.
6. **Torn guard:**
   - the whole pose `[0, n)` is copied again into a second member buffer and must be byte-equal to the first copy;
   - then `CheckStillWhole`.
   - This is stronger than re-reading 16 chains, and it is one `memcpy`. The pages were checked by `Load`, so it
     makes no new page query.
7. Only then is the pose returned: model space (for storing) and world space.

**New reasons** were appended before `Count`, so the aimbot's counts and names are unchanged: `ChestMissing`,
`JointTooFar` and `ImplausibleFigure`. A head read never returns them.

**Torn stress (harness, 2 s each).** A writer rewrites the whole pose between A and B (spine bent 25°, arms swung). Every
accepted figure must equal A or B in all 16 joints.

| Writer | Exact | Mixed accepted | Torn | Busy |
|---|---|---|---|---|
| Every 200 µs, busy flag on every write (as the game does) | 328,267 | **0** | 5,595 | 1,161 |
| Every 200 µs, 1 write in 4 without the flag | 325,838 | 1 | 5,587 | 768 |

The single mixed figure in the second row needs an unflagged write that is preempted mid-copy. That is the same limit as
the head read (`aimbot-impl.md` 15.2).

## 4. Budget and refresh policy, and why

`SkeletonEsp::Update` (`SkeletonEsp.cpp:54`), called from `AimAssist::UpdateSkeletonEsp` (`AimAssist.cpp:2226`).

**When it runs:**

- On the game thread, after `UpdateAimbot` and after the box ESP's `CollectActors`, so it reads the same actors the
  boxes are drawn for.
- With "ESP on" or "Skeleton ESP" off it reads nothing and clears its store.

**Which actors:**

- The box ESP's actors: alive, within the box ESP's Max distance, player skipped.
- Also within **Skeleton range** (default 40 m, slider 5 to 100 m).
- Also inside the camera cone (section 6, deviation 1).
- The nearest 64 of these are kept.

**Budget:** at most **Skeleton reads per frame** reads (default 12, slider 1 to 32).

**Order:**

1. The actor whose pose the reader already holds from the aimbot's good head read this frame. Its read is cheap: no
   second pose copy.
2. Then the one read longest ago.
3. On a tie, the nearest. On the first frame every figure is unread, so the nearest go first.

So each kept figure is read once every ⌈figures / budget⌉ frames. Advisor's point, checked in the harness: "nearest 6
every frame plus round robin" would leave some figures at age 4 with 30 NPCs, which makes them blink. Oldest-first
spreads the reads evenly.

**A figure not read this frame:**

- It is drawn from its **last good model-space pose, placed on this frame's `m_mTransform`** (`PlaceSkeleton`).
- That follows the actor's walking **and turning**. A stored world offset would only follow the walk.
- Only the animation is stale: at most 3 frames, about 50 ms at 60 fps.
- The world tests run again on the new matrix. A stored pose that fails them is not drawn.

**Age cap: 3 frames.**

- A pose older than that is dropped, and the figure draws nothing until a read succeeds.
- A failed read (busy, torn, anything) keeps the old pose until the cap.
- The prompt's other option, skipping figures that weren't read, would blink every unread figure every frame once
  there are more NPCs than the budget.

**Store and clearing:**

- 64 fixed slots of plain values: the actor id (a number, compared only), the model pose, and frame numbers. No
  pointers are kept.
- Cleared on a scene change (`m_SceneCleared`) and whenever either toggle is off.
- An actor that leaves the kept list loses its slot.

Fresh at 3 frames needs the visible NPCs within range to be at most 4 × budget, which is 48 at the default. While the
aimbot tracks a target in view, that target is the reused actor and is read every frame, so everyone else shares
budget − 1: the limit is then about 4 × 11 = 44. The harness rotates the aimbot's actor each frame, so it does not show
that case. Harness:

| NPCs within range | Budget | Reads per frame | Oldest pose drawn | Figure-frames not drawn |
|---|---|---|---|---|
| 10 | 12 | 10 | 0 | 0 |
| 30 | 12 | 12 | 2 frames | 0 |
| 30 | 32 | 30 | 0 | 0 |
| 40 | 12 | 12 | 3 frames | 0 |
| 44 (of 64) | 12 | 12 | 3 frames | 0 |

Past 48 (44 while the aimbot tracks), the figures read least recently blink one frame in five or more. Raising the
budget fixes it.

## 5. Cost per frame

Harness, this machine, synthetic memory, all pages resident, 600 frames each. The aimbot's single tracking read runs
first in each frame, as it does in the game.

| NPCs (budget 12) | Reads / frame | Pass µs avg | Pass µs worst | Per read |
|---|---|---|---|---|
| **10** | 10 | **62** | 139 | about 6 µs; 0.90 pose copies, 8.1 page queries |
| **30** | 12 | **73** | 116 | about 6 µs; 0.92 pose copies, 8.2 page queries |
| 30, budget 32 | 30 | 176 | 262 | 0.97 pose copies, 8.7 page queries |

- **`VirtualQuery`: 0 in every run.** The reader's budget is still 1 per frame in total, shared with the aimbot, which
  reads first. A skeleton read that needs a second one in the same frame fails as `unreadable memory` and keeps its
  stored pose.
- A skeleton read costs about 6 µs, against 4 µs for a head read: 14 more lookups and walks, plus the whole-pose recheck.
- The cost is capped by the budget, not by the crowd: 30 or 64 NPCs cost the same as 12.
- Fewer than 1 pose copy per read is the aimbot's head read being reused.
- **Render thread:**
  - up to 16 `WorldToScreen` calls and 15 lines per figure;
  - with thickness t, t lines per bone plus 2 more `WorldToScreen` calls per figure;
  - it copies a 14 KB frame once per draw.
- **In game:** cache misses on real memory will add to the 6 µs per read. The window and the dump show real numbers
  (pass µs, largest read, page queries, `VirtualQuery`).

## 6. Deviations

1. **No renderer frustum test before reading.**
   - `IsPointInsideViewFrustum` is a renderer call, available on the render thread only. The reads happen on the game
     thread.
   - The game thread therefore uses a **camera cone** instead: the camera's forward from `ReadCameraPose`, a 75° half
     angle plus `atan(1 m / distance)`, tested at foot + 1 m. Anything within 2 m of the camera is kept.
   - 75° covers half the diagonal of a 21:9 screen at a 90° vertical FOV (68.5°), so nothing on screen is cut. Some
     actors just off screen get read.
   - When `ReadCameraPose` fails (pitch past 80°), there is no cone test, only range.
   - On the render thread, a line is skipped if either end fails `WorldToScreen`, which happens behind the camera. A
     line partly off screen is drawn; the GPU clips it. The boxes' "whole box on screen" rule was not used for lines.
2. **Thickness is drawn as copies of the line**, 1 px apart across its screen direction. `DrawLine3D` has no width. The
   pixel offset is turned into metres on the pelvis's screen plane (`MakeScreenPlane`, as the boxes do). Range 1 to 4 px,
   default 1.
3. **A bad chain on an optional joint drops that joint**, not the figure. The chest is required. A map that is itself
   broken fails the figure.
4. **Default colour white**, not the box red, so figure and box are told apart. Thickness 1 px.
5. **The reads-per-frame budget is shared in spirit only.** The aimbot's reads (up to 17 on a lock frame) are not
   counted in the skeleton budget. The `VirtualQuery` budget (1 per frame) is shared.
6. **`BoneRead.cpp` is not additions only.** `Read` was split into `Load`, `CheckTorso`, `CheckStillWhole` and
   `PlaceHead` so that both reads share them. Behaviour is identical, as section 2's regression proof shows.
7. **The dump is new.** The box ESP had none. "Dump skeleton ESP to log" sits in the BOX ESP window.
8. **The ESP hide key is F11** (`docs/specs/box-esp.md`, changed 2026-12-16: the SDK stops all mod drawing while F11
   hides the UI). The skeletons follow the box ESP's gates exactly: "ESP on", and `OnDraw3D`, which F11 stops. The End
   panic key unticks the aimbot only, for the boxes and the skeletons alike.

## 7. Self-check

| Check | Result |
|---|---|
| Null check on every pointer | `Load` is unchanged from the head read: actor, interface, bd, network, X, begin, parent table, buckets and nodes are each checked against 0 and read through `CheckPages`. The skeleton adds only map lookups through `LookUp` and walks on the local copies. `__try/__except` is the backstop (`ReadSkeletonGuarded`). The render thread dereferences only our own copied frame and `Globals::RenderManager`, through the existing `ReadRenderCameraAxes` |
| Loops bounded | Joint table 14 × at most 2 IDs; map chain ≤ 64; parent walk ≤ n ≤ 400; actor pass ≤ 512; slot match 64 × 64; read loop ≤ 32; figures ≤ 64 × 15 lines × 4 copies |
| No pointers kept across frames | Slots hold an actor id (a number, compared only, as the aimbot does), a model pose, frame numbers and the last reason. `BoneReader`'s memo is an id and a frame serial, valid only while the buffers hold that actor, in the same frame |
| No allocation in per-frame code | Every buffer is a fixed member or on the stack: the second pose buffer (12.8 KB), 64 slots × 2, the 500-entry actor array, the frames, 512 candidates on the stack. The window draws the fail counts as one `ImGui::Text` per reason (`8274f737`), with no string building. `std::format` runs only in the dump, on the button |
| No `VirtualQuery` per read | Only through `CheckPages`'s existing budget: 1 per frame in total. Harness: 0 in every pass |
| No writes to game memory | None. Reads are `memcpy` out of game memory into our own buffers |
| No new hooks or game calls | None. New calls: `SDK()->WorldToScreen` and `IRenderer::DrawLine3D` on the render thread (the boxes use both), and `ReadCameraPose` (the existing `GetCurrentCamera` read) |
| `0x10FD0B0` never called | Yes. Lookups are our own checked reads |
| Aimbot code untouched | Yes. `TryGetHeadBone`'s results and costs are identical (section 2). The aimbot's `m_Calls` counts head reads only; skeleton reads have their own counter |
| Files touched | `Mods/AimAssist/Src/{AimAssist.cpp, AimAssist.h, BoneRead.cpp, BoneRead.h, SkeletonEsp.cpp, SkeletonEsp.h}`. Notes: this file, `tools/headbone/{bone_read_test.cpp, skeleton_tests.inc, build_test.bat, bone_read_test_output.txt}` |
| Offline | Nothing touches network or online features |

## 8. Merge check

- The skeleton pass relies on `UpdateAimbot` calling `m_Bones.BeginFrame()` **every frame, unconditionally, before**
  `UpdateSkeletonEsp` (`AimAssist.cpp:3264` on `headbone`). The sibling branch edits `UpdateAimbot`.
- If that call moves behind a condition after the merge, two things break:
  - the `VirtualQuery` budget never resets, so skeleton reads decay to `unreadable memory`;
  - the frame serial stops, so the reuse memo can outlive its frame.
- The fix would be one `BeginFrame` call at the top of `OnFrameUpdate`, with the one in `UpdateAimbot` removed.

## 9. Untested

- **Nothing ran in the game.**
- Seated, crouched and lying NPCs against the figure bounds. Only the harness rigs passed. Real rigs may place the foot
  joint or the chest elsewhere.
- **Whether real rigs have every ID.** Pass 1's table says yes for the standard rig. A rig without 25/50 draws no arms.
- **The real cost.** 6 µs per read is on resident synthetic memory. Real cache misses and page queries will be higher.
- How often reads come back busy or torn when there are 12 a frame rather than 1. The probe log showed 0.
- The camera cone on ultra-wide screens or with a very wide FOV mod.
- Thickness copies at screen edges and at very short range.
- Ragdoll, knocked-out and cutscene NPCs. Dead NPCs are not in the box ESP list, so they get no figure.
- Whether the user notices a 3-frame-old pose at the budget limit.

## 10. Least sure

**Whether the pose array matches the drawn body on every NPC.**

- The head joint was checked in game on standing, seated and walking NPCs, but arms and legs were seen on only one NPC
  (the BoneProbe overlay). A rig whose limbs use other IDs, or an NPC whose network pose is not the rendered one (a
  scripted animation, a cutscene, a far LOD), would show a figure that passes every bound but sits off the body.
- The bounds stop garbage, not a plausible wrong pose.
- Test S2 and S3 answer it.

## 11. In-game test script: skeleton ESP

- Offline, single-player, a Hitman 1 mission. Paris or Sapienza: crowds, seated and walking NPCs.
- **Install is not part of this.** The user copies the DLL as in `aimbot-impl.md` section 9, from
  `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-aimtune\_build\x64-Release\Mods\AimAssist\AimAssist.dll`.
- First check the log for the head bone init line with PE timestamp `0x6B128685`.
- Open the BOX ESP window. Tick **ESP on**. **Skeleton ESP** starts off.
- After each step press **Dump skeleton ESP to log**.

**S0. Frame rate.**

1. Stand in a crowd (Paris fashion show floor) with the BOX ESP window open, ESP on, Skeleton ESP off. Note the fps.
2. Tick Skeleton ESP. Note the fps again.
- Expect no visible fps change.
- In the window: "Reads this frame" 12 or fewer, "largest read" under about 50 µs, "pass" under about 300 µs, and
  VirtualQuery 0 most frames.

**S1. Standing NPC, 10 m.**

- Expect a white stick figure inside the box: head, spine, both arms and both legs. The lines should sit on the body.

**S2. Walking NPC.** Follow one for 5 s.

- Expect the figure to move with the body and its legs to swing.
- Note any lag behind the body, or jitter.

**S3. Seated NPC** (a café or bench).

- Expect a figure with bent legs, sitting on the seat, not floating or standing.
- If there is no figure, the dump line for that NPC gives the reason.

**S4. Lying NPC, if you can find one** (a sunbather in Sapienza).

- Expect a flat figure, or no figure with a reason. Never a distorted one.

**S5. A group of 10.** Stand facing 10 or more NPCs within 40 m.

- Expect every one drawn, or the window's "from a held pose" counter going up, with no blinking.

**S6. Sliders.**

- **Skeleton range** to 10 m: only near NPCs get figures. Then back to 40.
- **Skeleton reads per frame** to 1 with a crowd in view: figures far from you start blinking or disappearing. That is
  expected: one read a frame can't keep more than 4 fresh. Then 32: note the fps and "pass" µs. Then back to 12.

**S7. Colour and thickness.** Pick a colour, then set thickness 1, 2, 3, 4.

- Expect thicker lines, still on the body, with no stray lines.

**S8. Toggles.**

- Untick ESP on: figures and boxes go.
- Press F11: everything hides.
- Reload the mission (scene change): no figures from the old scene.

**What to paste back** (the `[AimAssist] skeleton` lines from the dumps):

- S0's two fps numbers and the cost line;
- S3's and S4's per-NPC lines;
- S5's first dump line and the fails line;
- S6's cost line at 32 reads per frame;
- a screenshot of S1 and S3 if you can.

| You see | Meaning |
|---|---|
| Figure offset from the body on some NPCs | The pose is not the rendered one for that NPC (section 10). Paste its dump line |
| "nothing to draw" high, with fails "pose busy" or "pose torn" | Reads collide with the game's writes. Paste the fails line |
| `VirtualQuery` above 0 often, or "largest read" over 200 µs | Pages outside the working set. Paste the cost line |
| A seated NPC with no figure, "head to foot not a body length" | The figure bound is too tight. Paste the line |
| Arms missing on every NPC | The rig lacks IDs 25/50. Paste a dump line |

**Pass:** S0 with no fps change, S1 to S3 with figures on the body, no distorted figure anywhere, no crash.
