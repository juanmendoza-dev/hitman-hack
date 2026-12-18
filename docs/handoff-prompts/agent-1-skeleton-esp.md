# Agent 1: skeleton ESP for every NPC (stick figure)

Paste this whole file as the first message of a fresh session. You have no memory of this project; this file and the
files it names are everything you know.

## 1. Role and stakes

You are Agent 1, the **implementer**. You add a **skeleton ESP**: a simple stick figure drawn over every NPC the box
ESP already draws, using the real bone data. The user's words: "it doesn't have to be one to one, just a simpler render
of the bones, like the legs, like a stick man; a basic 2D version is fine."

Background: the bone data path was confirmed in-game with the throw-away `BoneProbe` mod (it drew a full skeleton but
only on the one nearest NPC, and lagged until the per-read `VirtualQuery` was removed). The aimbot then got a
hardened subset of it, `Mods/AimAssist/Src/BoneRead.cpp` (`TryGetHeadBone`, tested in-game: head aim works on standing,
seated and walking NPCs, no lag). You extend that module to read the **whole needed pose** and draw it for **all**
NPCs. The danger is the same: you read memory another thread writes, and doing it for 30+ NPCs a frame can lag. An
Agent 2 reviewer will read your diff and try to break it.

## 2. Task

1. **Bone read for the skeleton.** In `BoneRead.h/.cpp` add a function (name your choice, for example
   `TryGetSkeleton`) that, for one actor, returns world-space positions for a fixed set of joints, or a reason code on
   failure. It reuses the verified chain and every existing check (vtables, count, one bulk pose copy with the busy /
   torn guard, bulk parent table copy, global-ID to rig-index map, parent walk on local copies, conjugate
   rotation, actor `m_mTransform`). Do not duplicate that code: share one internal "load rig and pose once per actor"
   step with `TryGetHeadBone`, so a frame that needs both reads the pose only once. Do not change the head-bone
   function's behaviour.
2. **Joint set (global bone IDs, from `docs/specs/bone-head-index-research.md`):** pelvis 1, spine 2 to 4 (use 4 as
   chest), neck 5 or 6, head 7, left thigh 8, calf 12, foot 13, right thigh 16, calf 20, foot 21, left upperarm 25,
   forearm 29, hand 33, right upperarm 50, forearm 54, hand 58. Draw lines: head-neck-chest-pelvis; shoulders (chest to
   each upperarm), arms (upperarm-forearm-hand); hips (pelvis to each thigh), legs (thigh-calf-foot). If a joint is
   missing from a rig, skip its line, do not fail the whole figure. Verify the IDs against the research doc before use.
3. **Sanity tests per figure** (same spirit as the head bone: reject, never draw garbage): all points finite; figure
   height (lowest foot to head) plausible and within a few metres of the actor's foot; every joint within about 2.5 m
   of the pelvis; head above the pelvis (relax for lying poses as the head-bone code does); not an identity / all-zero
   rig. A failed NPC draws nothing (or just the box) and shows its reason in the dump; it never shows a distorted
   figure.
4. **Drawing.** Use the same projection and line path the box ESP uses (`WorldToScreen`, `DrawLine3D` or the existing
   ImGui draw route; read how `AimAssist.cpp` draws the boxes and follow it). Behind-the-camera joints: skip the line,
   as the box code does. Colour: a setting, default the same as the box colour or white; line thickness setting.
5. **Cost control (this is the part that matters).** Do **not** read every NPC every frame at full cost. Plan, and
   confirm with the model:
   - Only NPCs the box ESP would draw (alive, in range, on screen by the frustum test) and within a skeleton range
     setting (default 40 m, slider).
   - A per-frame budget of **at most N skeleton reads** (default 12, slider), nearest first, round-robin for the rest.
     An NPC not refreshed this frame is drawn from its **last good pose re-based on its current foot position** or
     skipped; choose one, justify it, and cap its age (for example 3 frames, then skip). Keep stored poses as plain data
     (no pointers across frames), cleared on scene change.
   - No heap allocation, no `std::format`, no `VirtualQuery` per read in per-frame code. At most one `VirtualQuery` per
     frame, as the head-bone code does.
   - Measure and show in the existing window: skeleton reads this frame, microseconds largest, NPCs drawn, NPCs failed
     with reasons count. Compute the model cost for 10 and 30 NPCs.
6. **Controls:** "Skeleton ESP" tickbox (default **off** until the user turns it on), colour, thickness, range, reads
   per frame. Add them to the existing ESP panel in one small block. Honour the existing ESP hide key and master toggle
   the box ESP uses.
7. **Not in scope:** aimbot changes, the head-bone aim code, the new UI, target filters, hostile / civilian colouring.

## 3. Where

- Worktree (already exists, do not create another): `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-aimtune`,
  currently on branch `aimtune` (`8ee256b1`, now an ancestor of `headbone`). Check `git status` is clean, then
  `git checkout -b espskel headbone` (this keeps its existing build folder, so the build is incremental).
- Your files: `BoneRead.h/.cpp` (additions only), new `SkeletonEsp.h/.cpp` if it helps, and a small block in
  `AimAssist.cpp/.h` for the draw call, settings and the panel controls. Add new `.cpp` files to the mod's CMake list if
  needed. **Do not touch the aimbot code.** Another agent is editing it on a different branch.

## Project context and ground rules (verbatim)

Project: a single-player, offline-only aimbot and ESP for HITMAN World of Assassination, an internal DLL mod on the
open-source ZHMModSDK (C++ mod loader, upstream `OrfeasZ/ZHMModSDK`). The user does not write C++; agents write and
review the code and the user tests in-game. Agent 0 plans, Agent 1 (you) implements, Agent 2 reviews.

1. **Offline / single-player only.** Never touch online features: Elusive Targets, leaderboards, server-side
   progression, anything that talks to the game's servers. Don't help build, ship or share anything that works online.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. **Never install into the game folder** unless the user says so. Build output stays in the build folder until the
   user asks for an install.
4. Never push to the upstream ZHMModSDK remote. It is someone else's repo. Commits in the SDK clone stay local.
5. If a request would cross rule 1, say so plainly and propose an offline alternative.

Extra rules: do **not** use the `gwt` helper and never run `git push` inside any SDK clone or worktree (its `origin` is
the upstream repo). No new dependencies. Reads of game memory only through the checked helpers already in
`Mods/AimAssist` (cheap page check, bulk copies; **no `VirtualQuery` per read**, that was a lag bug). Never call the
game's own head lookup at RVA `0x10FD0B0` (null deref on a miss). Do not run the game; the user tests it.

## Parallel work: stay in your lane

Three things happen at the same time on three branches, all off `headbone` (`98b194cb`): (a) this task, (b) a
sibling Agent 1 doing either the skeleton ESP (new files `SkeletonEsp.*`, and `BoneRead.*` additions) or aimbot
reactivity (aimbot code in `AimAssist.cpp`), (c) Agent 0 designing a new UI that will later replace the panels. The
user merges the branches afterwards. To keep merges clean:

- Keep your edits in your own files or in clearly separate blocks of `AimAssist.cpp` / `AimAssist.h`. No reformatting,
  no renames, no moving code, no refactors of code you do not need.
- Do not restructure the existing ImGui panels (the new UI will replace them). Add new controls to the existing panel
  in the existing style, in one small block each, so they are easy to move.
- Before your last commit run `git diff headbone --stat` and say in the report which files you touched.

## Environment (common)

- Disk: C: has about 17 GB free. **Do not create a new worktree.** Use the existing one named below (it already holds a
  build, so the build is incremental). If free space is under 8 GB, stop and tell the user.
- Build in your worktree (Git Bash), replacing `<WT>` with your worktree path:
  `PATH="$HOME/.cargo/bin:$PATH" RUSTUP_TOOLCHAIN=nightly cmd //c "<WT>\build-aim.bat"`. Without
  `RUSTUP_TOOLCHAIN=nightly` the Rust step fails (unrelated to your code). DLL:
  `<WT>\_build\x64-Release\Mods\AimAssist\AimAssist.dll`. Do not copy it anywhere.
- Game: `HITMAN3.exe` **3.300.1.0**, PE timestamp `0x6B128685`.
- Notes repo (reports): `C:\Users\superCookie\Desktop\hitman hacks`, branch `main`. Commit and push freely there: small
  human commit messages, no AI attribution, never force-push. SDK commits stay local.
- Read `docs/reviews/aimbot-impl.md` sections 14 and 15 (fight tracking, head bone) for how the current code works.

## 4. Read these first

1. `docs/reviews/aimbot-impl.md` section 15 (how the head-bone read works, checks, bounds, deviations, what the
   probe logs showed about busy / torn reads) and `Mods/AimAssist/Src/BoneRead.h/.cpp`.
2. `docs/specs/bone-head-index-research.md` (layout, global bone IDs, conjugate rotation recipe) and
   `docs/specs/box-esp.md` plus the box drawing code in `AimAssist.cpp` (frustum test, projection, line drawing).
3. `tools/headbone/` (the off-game harness for `BoneRead.cpp`): extend it to test your new function with the same
   synthetic rigs, plus a seated and a lying pose.

## 5. Definition of done

1. Builds with no warnings from your code. Quote the `BUILD OK` line. The DLL imports only `ZHMModSDK.dll` and
   `kernel32.dll` (check with `dumpbin /imports`).
2. A new section **17. Skeleton ESP** in `docs/reviews/aimbot-impl.md` (or a new `docs/reviews/skeleton-esp-impl.md`
   if you prefer; say which): the joint set and IDs checked against the research doc, the shared load step, every check
   and sanity bound with its reason, the budget and refresh policy and why, cost per frame for 10 and 30 NPCs from the
   harness, a **self-check** (null check on every pointer; loops bounded; no pointers kept across frames; no
   allocation in per-frame code; no writes to game memory; no new hooks or game calls; `0x10FD0B0` never called;
   files touched), deviations, what is untested, the one thing you are least sure about.
3. A short in-game test script for the user (offline, Hitman 1 mission): fps with the window open and Skeleton ESP off
   then on in a crowd; standing, walking, seated and lying NPCs; a group of 10; range and budget sliders; colour and
   thickness; what the dump shows; what to paste back. Install is not yours to do.
4. Commit in small logical steps (local SDK commits; notes pushed to the notes repo).

## 6. Report back (in chat)

Eight lines at most: build result, branch and last commit, DLL path, what you built, the cost numbers, the budget
policy, the one risk you are least sure about, the path of the notes section.

## 7. Stop conditions

Stop and ask the user if: free space on C: is under 8 GB; the research doc and the code disagree on an ID or
convention; you would need a new hook, a game call or a write to game memory; a read can only be made safe with a
per-read `VirtualQuery`; anything would touch online features.

Hard constraints again: offline only, reads only, no `VirtualQuery` per read, per-frame budget respected, never call
`0x10FD0B0`, failed rigs draw nothing, do not edit the aimbot code, do not touch other worktrees or the main clone,
never push an SDK clone, no install.
