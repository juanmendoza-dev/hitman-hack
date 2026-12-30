# Hitman Hacks

## What this project is

A single-player-only cheat / aim-assist mod for **HITMAN 3** (World of Assassination trilogy, Steam), built as an
internal DLL mod on top of the open-source **ZHMModSDK** (a C++ mod loader and SDK for HITMAN 3).

- The user does not write C++. All code is written by Claude agents ("vibe coded"), reviewed by another agent,
  and tested in-game by the user.
- Target features (decided by the user 2026-12-15): (1) an **aimbot**, head only (not a soft aim assist);
  (2) a **box ESP** that draws a highlighted box around every nearby NPC. Both offline only. Both must be
  efficient: performance is a stated goal, expect many iterations. Anything beyond these two is not decided.
- Implemented so far: the read-only actor and camera probe, and the box ESP (built and reviewed, not yet tested in-game). See
  "Status and next steps" below.

### Ground rules

- **Offline / single-player only.** The mod must never touch online features: Elusive Targets, leaderboards,
  server-side progression, or anything that talks to the game's servers.
- Don't ship or share anything that works online.
- No game-file or save modification outside the SDK's normal mod mechanism.
- Never install into the game folder without the user saying so. Build output stays in the project's build folder
  until the user asks for an install.

## Where the code lives (since 2026-12-26)

Read this first. It replaces anything older about the SDK clone, its branches and `hitman-internal`.

- All mod code is in this repo: `Mods/AimAssist`, `Mods/Recorder`. Edit, commit and push here (`origin`, the public
  `hitman-hack` repo). Never commit mod source in the SDK clone or its worktrees, and there is no `mine` remote:
  `hitman-internal` was deleted on 2026-12-26.
- The SDK clone `projects\hitman-aim\ZHMModSDK` stays on its branch `hitman-hack`: pinned upstream plus our few SDK
  changes, which are saved here as `sdk/aimassist.patch` (how to regenerate: `sdk/README.md`).
- Build: `build-aim.bat` in this repo. Output is still in the clone's `_build\x64-Release`. Never installs.
- The worktrees `ZHMModSDK-headbone` and `ZHMModSDK-aimtune` are old copies. Don't use them.
- Older commit hashes in these notes and in `docs/` are from the SDK clone. `docs/mod-commit-map.txt` gives the new ones.

## Workflow: three agents

| Agent | Model | Effort | Role |
|-------|-------|--------|------|
| **Agent 0** | Sonnet 5.5 | medium | Brainstorming and planning with the user. Research, reverse-engineering verification, specs. |
| **Agent 1** | Opus 5.5 | extra high | Implementer. Writes the C++ code, including any heavy math (aim angles, projections, smoothing). |
| **Agent 2** | Opus 5.5 | extra high | Reviewer. Reviews Agent 1's code only. Does not write the feature itself. |

### Flow

1. **Agent 0 + user** brainstorm a feature and write a short spec (what it does, which SDK hooks/structs it needs,
   how to test it in-game, what "done" means).
2. **Agent 1** implements the spec, builds it, and reports what it did and what is untested.
3. **Agent 2** reviews the diff against the spec: correctness, crashes (null/dangling pointers are the main
   risk in an injected DLL), game-update fragility, and the ground rules above. It reports findings; Agent 1 fixes.
4. Repeat 3 until Agent 2 is satisfied.
5. **The user** tests in-game, offline, and reports back to Agent 0.

### Decisions (2026-12-15)

- Specs live in `docs/specs/<feature>.md`, reviews in `docs/reviews/<feature>.md`, handoff prompts in
  `docs/handoff-prompts/`.
- One branch per feature in the SDK clone. Agent 1 commits. Agent 2 never edits implementation files.
- Mod code lives in the SDK clone (private fork of ZHMModSDK), pinned to base commit `a3e3621f` (matched the
  installed game 3.300.0.0; the game is now 3.300.1.0, see "Status and next steps"). Specs, reviews and tools stay
  in this repo. Not a submodule.
- The SDK clone's `origin` is upstream (someone else's). Nobody pushes to it. Until the user creates a private
  repo and says so, SDK-clone commits stay local.
- Build order: probe, then box ESP, then aimbot. The ESP reuses the probe's actor and camera reads. The aimbot
  also needs a head position, and the SDK has no head-bone lookup (checked 2026-12-15), so that needs its own
  research spec first.
- Agent 2 is not run on every feature. Agent 0 decides per feature, by risk (writes to game memory, hooks,
  unconfirmed offsets: yes; UI, tuning, renames, reuse of confirmed reads: no) and tells the user in one line.
  Rules are in `docs/handoff-prompts/agent-0.md`. Agent 1 self-checks every time.
- UI: one basic ImGui window (the SDK already uses ImGui, same as the probe). Controls for now: ESP on/off, ESP
  box colour, aimbot on/off, aimbot smoothing slider (0 = instant snap). Looks and extra options improve over
  later iterations.
- Performance rule for all features: no heap allocation or per-frame scans beyond one pass over the actor array,
  no pointer caching across frames, and work only for actors inside a distance cap.
- First feature: read-only actor and camera probe (`docs/specs/actor-camera-probe.md`). No aim logic until the
  struct offsets it reads have been confirmed in-game.

## Status and next steps (2026-12-16)

Actor and camera probe (`docs/specs/actor-camera-probe.md`):

- Implemented by Agent 1 on SDK branch `probe` (`a3e3621f..2561117d`, local commits only). Built clean.
  Report: `docs/reviews/actor-camera-probe-impl.md`.
- Installed into the game folder at the user's request (report section 6). The SDK panel opens with **Insert**
  (`console_key = 0x52` in `Retail\mods.ini`; Numpad 0 with NumLock off also opens it). F11 hides or shows the
  whole SDK UI.
- **In-game test passed** (user, offline, 2026-12-16): all eight checks in report section 7. The user saw the
  markers sit on the NPCs.
- The "Dump snapshot to log" button was **not** pressed, so there are no logged numbers yet. Optional next
  session: load a mission, Insert, click the dump button, then read `HITMAN 3\ZHMModLoader.log` (game root, not
  `Retail`; wiped at every launch).
- **The game updated itself to 3.300.1.0** (Steam, 2026-12-16 00:19, before the test). So the probe's offsets
  were confirmed on 3.300.1.0, with an SDK built from `a3e3621f` (made for 3.300.0.0). The log showed
  `ZWorldInventory_DestroyItem` unresolved (only the Editor mod uses it; upstream `d5aa0173` updates it) and the
  `SetUnhandledExceptionFilter` patch failing (crash reporting only, which is off). Details: report section 8.
- Agent 2 has **not** reviewed the probe code yet.

Open decisions and next steps:

1. DONE 2026-12-16: probe offsets confirmed on 3.300.1.0 by a live dump (report section 9). Not yet seen: `IsAlive` on a dead NPC.
2. Pattern re-scan done: `d5aa0173` resolves all patterns on 3.300.1.0 (`docs/version-check.md`). Remaining: user decides whether to move the SDK base from `a3e3621f` to `d5aa0173` (targets 3.300.1.0) and re-run
   `tools/verify_patterns.py`, as `docs/version-check.md` recommends after an update. Rebuild and re-test the probe
   after that.
3. Agent 0 + user: whether Agent 2 still reviews the probe. It's read-only and passed in-game, but the next
   features build on the same reads.
4. User: consider Steam's "Only update this game when I launch it" for HITMAN 3, so the game can't change version
   under the mod between sessions.
5. Box ESP spec approved 2026-12-16 (`docs/specs/box-esp.md`): 2D box, 60 m cap, no boxes on dead NPCs, red default.
   Implemented on SDK branch `esp` (local only), built clean. Report: `docs/reviews/box-esp-impl.md`.
   Agent 2 reviewed it (`docs/reviews/box-esp.md`): FIX THEN OK, two Medium findings (F1 box cap counted
   candidates, F2 camera axes re-read on the render thread). Agent 1 fixed both (`92dfec4a..cfaf2fb9`, report
   section 9), built, not run. User decision: F11 hides the boxes too. **Next: install the new `AimAssist.dll`
   when the user says so (back up `Retail\mods\AimAssist.dll` first), then the in-game test (report section 8).**
   Still unseen in-game: `IsAlive` on a corpse, `DrawLine3D` on this install, whether the F2 guard ever fires.
   **UPDATE 2026-12-16 evening: `aimtest` build installed, ESP tested by the user and works** (N 12, M 6, boxes
   sit on NPCs; `DrawLine3D` confirmed). Corpse `IsAlive` confirmed (dead NPCs lose their box). Still unconfirmed: F2 guard, 200 m crowd. Nudge test
   nudge test ran: look names seen (`eIAKBMLookHorizontal/Vertical`), the camera turned to the target in 0.26 s with no overshoot (gain about -0.06 deg per unit). Approach A works. User confirmed everything ran fine (aim key, 47 aiming, steps 5 to 7). Log copy in `docs/logs/`. Backup of the old probe DLL: `Retail\AimAssist.dll.bak-probe`.
6. Head position research done (`docs/specs/head-position-research.md`): the SDK has no bone lookup. Plan: head =
   foot + 1.65 m, skip dead NPCs; the `CalculateBounds` box top is worth one in-game test (DebugMod "Render position
   boxes" on a seated NPC, or a probe marker). Real bone data would need a disassembler or an offsets list for
   3.300.1.0 (user is looking for a site; unverified until checked and probed). Open: skip knocked-out NPCs
   (check untested).
7. Aim-apply research done (`docs/specs/aim-apply-research.md`): internal path is a detour on
   `ZInputAction::Analog` adding a delta to the mouse-look actions, so the game turns its own camera and aim.
   No game-memory writes, no OS input. Trigger: hold right mouse (read through the SDK key-binding system, as
   FreeCam does) with the toggle on; the aimbot will use the same trigger. Fallback: the `SGameInput` array.
   Unproven in-game: that the look action names still reach the function, the gain, and that our right-mouse
   binding doesn't steal the button from the game.
8. Next: Agent 1 builds the nudge test (prompt `docs/handoff-prompts/agent-1-aim-nudge-test.md`, branch
   `aimtest` off `esp`), then Agent 2 reviews it (hook plus changed input values: yes), then the user tests at home
   (spec section 5). The aimbot spec is drafted after the result.

9. 2026-12-16: Agent 2 reviewed the nudge test (`docs/reviews/aim-nudge-test.md`): FIX THEN OK (F1 u_ref cap, F2 drift,
   five Lows). The nudge ran fine in-game anyway. Aimbot v1 spec approved (`docs/specs/aimbot.md`, user answers at
   its end, includes a target-filter UI option). Next: Agent 1 builds it on branch `aimbot` (prompt
   `docs/handoff-prompts/agent-1-aimbot.md`), then Agent 2 reviews, then install and test.
   Update: Agent 1 built it (branch `aimbot`, `1d783e49..3585b1ee`, report `docs/reviews/aimbot-impl.md`). Agent 2 prompt: `docs/handoff-prompts/agent-2-aimbot.md`.
   Agent 2 reviewed it (`docs/reviews/aimbot.md`): FIX THEN OK, A1 and A2 High, A3 to A5 Medium, A6/A7 Low. Safe to install for the first test steps with conditions (FOV 5 deg or more, no scope/precision aim/sensitivity change between presses in one scene). Fix prompt: `docs/handoff-prompts/agent-1-aimbot-fixes.md`. Idea parked: spinbot (needs research task first, see chat).
   2026-12-17 first in-game test: aimbot installed (backup `Retail\AimAssist.dll.bak-aimtest`). User feedback: lock-on is slow, and the mouse can still pull the view off the head. Fix prompt: `docs/handoff-prompts/agent-1-aimbot-hard-lock.md` (hard lock = replace the user's look value while locked, faster lock, lock speed slider).

10. 2026-12-17: hard lock build installed and tested by the user (backup `Retail\AimAssist.dll.bak-prehardlock`). Feels good, but seated NPCs get missed (head = foot + 1.65 m). User wants bone ESP too, so both need real bone data. Dumpspace has no Glacier games; the Nexus Dual Wield write-up has no usable offsets (3.280 only). User skipped the `CalculateBounds` probe. REA (`github.com/morluto/rea`) installed for Claude Code 2026-12-17 (MCP + skill, config backup `~/.claude.json.rea.backup`); it still needs JDK 25+ and Ghidra 12.2+ (user to set up). Research prompt: `docs/handoff-prompts/agent-1-bone-research.md` (static analysis on a copy of the exe, about 120 tool calls, deliverable `docs/specs/bone-data-research.md`). Agent 2 skipped for the research (read-only); needed for the bone read that follows.

11. 2026-12-17: bone probe built (branch `bonememprobe`), Agent 2 reviewed (`docs/reviews/bone-probe.md`: OK, 1 Medium GetBoneID lock, 6 Low), installed and run by the user on two NPCs (log `docs/logs/2026-12-17-boneprobe-ZHMModLoader.log`). Chain passes steps 1 to 8, n = 231, array is per NPC and live, `GetBoneID("head")` = 7. Index 7 is not confirmed as the head and NPC 2's index 7 looks different from NPC 1's. No dead NPC dumped. Do not use the SDK mod list OK button: unloading aimassist crashed the game. Pass 2 research prompt (head index, parent table, root frame): `docs/handoff-prompts/agent-1-bone-index-research.md`.

12. 2026-12-17: pass 2 research done (`docs/specs/bone-head-index-research.md`): head index via per-NPC hash map at `bd+0x128`, parent table `bd+0x78/+0x80`, game rotates by the conjugate quaternion. Static only, unrun. Probe v2 prompt: `docs/handoff-prompts/agent-1-bone-probe-v2.md` (branch `bonememprobe2`, then Agent 2 review, then user test, then ESP and head aim).

13. 2026-12-17 idea parked, user wants it: **spinbot / helicopter**. 47's own player model spins (internal, CSGO-style), not the camera. Offline only, so it fits the ground rules, but it is cosmetic in Hitman: NPC detection doesn't use model yaw, and wall-peeking is ESP, not spinning. Needs a research task first (read-only): how 47's model rotation is stored, whether the game rewrites it every frame, and whether the camera, aim and the aimbot hard lock depend on it. Then a spec. Agent 2 needed (writes to game memory). Open design points: spin must pause while the aimbot is locked, and the camera must not follow the spin. Start after probe v2, bone ESP and head aim.

14. 2026-12-17 night: probe v2 fixes (`ebfcb510`, lag gone, skeleton overlay works on the nearest NPC only) and head-bone aim (`headbone` 98b194cb, built on `aimtune` 8ee256b1 so it includes lead + auto switch) installed and tested by the user (backup `Retail\AimAssist.dll.bak-hardlock`). Result: accuracy "a lot better, love it". Complaint: sometimes slow to re-lock after a kill. Wants the skeleton ESP on all NPCs (simple stick figure) and a custom UI. Agent 2 has not reviewed the tracking diff or the head-bone diff yet (one combined pass is planned). Three parallel tasks, no new worktrees (disk 17 GB free): skeleton ESP `docs/handoff-prompts/agent-1-skeleton-esp.md` (worktree `ZHMModSDK-aimtune`, branch `espskel` off `headbone`), aimbot reactivity `docs/handoff-prompts/agent-1-aimbot-reactivity.md` (worktree `ZHMModSDK-headbone`, branch `aimreact`), UI design draft `docs/specs/custom-ui.md` (Agent 0; build after the two merge; needs a small SDK patch to skip the SDK menus, Agent 2 needed).

15. 2026-12-18: skeleton ESP (`espskel` 8274f737) and aimbot reactivity (`aimreact` 421ec58e) built by Agent 1; merged cleanly in worktree `ZHMModSDK-headbone` on branch `aimreact` (merge b9167162, BUILD OK, local only). DLL `ZHMModSDK-headbone\_build\x64-Release\Mods\AimAssist\AimAssist.dll` (2296320 bytes), installed (verified identical 2026-12-20, backup `bak-headbone`). Next: install on the user's word (back up as `AimAssist.dll.bak-headbone`), user tests skeleton (skeleton-esp-impl.md section 11) and R0-R6 (aimbot-impl.md section 16), then decide the two reactivity safety questions (turn cap 1 to 2 deg, calibration near a shot) from the R4 numbers; Agent 2 combined review prompt still to write (tracking, head bone, reactivity, skeleton); custom UI after that.

## Environment (as of 2026-12-16)

- OS: Windows 11. Editor: VS Code. Compiler: Visual Studio 2026 Community (MSVC 14.50, Windows SDK 10.0.26100).
- Game: `C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3` (D3D12 build, `Retail\HITMAN3.exe`),
  **version 3.300.1.0** since 2026-12-16 (SHA-256 `2856380E…F24F8F`). ZHMModSDK (our `probe` build) is installed in
  `Retail`; to remove it, delete `Retail\dinput8.dll`.
- SDK clone and build: see "Where the code lives". The upstream remote is someone else's repo and must not be
  pushed to. The build needs Rust **nightly**, which `build-aim.bat` sets itself.
- GitHub: `git push` to this notes repo works (used 2026-12-16). The `gh` CLI token was invalid on 2026-12-15 and
  hasn't been rechecked.
- Disk: about 39 GB free on C: after the first full build (2026-12-16).

## First task for Agent 0: verify the SDK matches the installed game

The SDK finds functions in `HITMAN3.exe` by byte patterns and hard-coded layouts, and its README says it breaks
after game updates. Before planning features, confirm that the SDK source in the clone matches the game version
installed here:

1. Record the installed game build (file version, size, SHA-256 of `HITMAN3.exe`, Steam build id).
2. Find which game version the SDK's latest release and source target.
3. Check the SDK's signatures and patterns against the installed `HITMAN3.exe`. Report matches and misses.
4. Write the result to `docs/version-check.md` and say clearly whether the SDK is usable as-is.

16. 2026-12-21: user: reactivity good, skeleton ESP works with no fps drop, bone probe useless. Custom UI approved (SDK-patch route, Insert shows only our window; spec decisions 4-9 in `docs/specs/custom-ui.md`). Agent 1 prompt: `docs/handoff-prompts/agent-1-custom-ui.md` (worktree `ZHMModSDK-headbone`, branch `ui` off `aimreact`). Agent 2 needed (modified `ZHMModSDK.dll`, UI focus and input). Next after that: persistent gain cache (aimbot calibrates on every scene's first press; keep it across scenes, keyed by FOV, saved to a file; Agent 2 needed). `Retail\mods\BoneProbe.dll` to be moved to `mods-disabled\` at install time, on the user's word.

17. 2026-12-21: custom UI build (`ui` 94265779) installed for a first look, before Agent 2 review. Backups in `Retail`: `ZHMModSDK.dll.bak-preui`, `AimAssist.dll.bak-preui`, `mods.ini.bak-preui`. `hide_sdk_menus = true` added to `[sdk]`. `BoneProbe.dll` moved to `Retail\mods-disabled\`. Rollback: report section 9 of `docs/reviews/custom-ui-impl.md`. Agent 2 review of the ui diff still to do.

18. 2026-12-21: user: custom UI works perfectly. Next: persistent gain cache so ticking the aimbot is ready to go with no calibration twitch. Prompt: `docs/handoff-prompts/agent-1-gain-persist.md` (worktree `ZHMModSDK-headbone`, branch `gaincache` off `ui`). Agent 2 needed (stored value drives input size; stops must still work on it). Agent 2 has still not reviewed the `ui` diff; plan one pass over `ui` and `gaincache` together.

19. 2026-12-21: SDK clone pushed to the user's private repo `github.com/juanmendoza-dev/hitman-internal` as remote `mine` (all branches and tags, full history; clone was shallow, unshallowed first from upstream, read only). `origin` stays upstream, never pushed. Remote `main` still holds only the README; our default branch is `master`. Re-push after new commits: `git push mine --all` in the SDK clone.

20. 2026-12-21: gain persist built by Agent 1 (`gaincache` 9374c8dd, off `ui`, 4 commits, BUILD OK, local only, not installed). Cache keyed on the look names (slot indices change between launches), kept across scenes, saved as one line `[gain] stored = v1|pe|yaw|pitch|fov|names` in `Retail\mods\aimassist.ini` after a press that kept a measurement, deleted on every drop. Cross-scene/launch stability and the sensitivity effect are unverified (one gain on record). Notes and test script G1-G6: `docs/reviews/gain-persist-impl.md`. Open: Agent 2 review (ui + gaincache together), install on the user's word. Still per launch: tick "Find look inputs" and move the mouse before the Aimbot box enables.

20. 2026-12-21: `gaincache` done by Agent 1 (`9374c8dd`, notes `docs/reviews/gain-persist-impl.md`, pushed to `mine`). It found the Aimbot box is still greyed each launch until "Find look inputs" is ticked and the mouse moved (look names + u_ref). Prompt for the fix: `docs/handoff-prompts/agent-1-aimbot-ready.md` (branch `ready` off `gaincache`). Then one Agent 2 pass over `ui`, `gaincache` and `ready`, then install and test.

21. 2026-12-21: aimbot ready built by Agent 1 (`ready` eca0163d, off `gaincache`, 6 commits, BUILD OK, local only, not installed). Ticking Aimbot is all it needs: while ticked the detour records the two look names itself (name copy + 4 hash compares per call, 15.6 ns measured off-game) and claims their slots at value 0, and u_ref is sampled from normal mouse moves. u_ref stored in its own line `[gain] uref = u1|pe|value|name` (bounds 0.5 to 120, written when the live median moves >5%, max once a minute). A calibrating press on a stored u_ref sends half pulses. Correction: aimbot tracking doesn't use u_ref, only the calibration pulses do. Least sure: passive sampling probably gives a bigger u_ref than the slow sweep, so a bigger first twitch. Notes and test script R1-R8: `docs/reviews/aimbot-ready-impl.md`. Open: Agent 2 pass over `ui`, `gaincache`, `ready`; install on the user's word.

21. 2026-12-21: `ready` done by Agent 1 (`eca0163d`, notes `docs/reviews/aimbot-ready-impl.md`, branch pushed to `mine`). Built, not run. Agent 2 needed: one combined pass over `3585b1ee..eca0163d` (tracking, head bone, reactivity, skeleton, UI plus SDK patch, stored gain and u_ref). Prompt `docs/handoff-prompts/agent-2-combined-review.md`, output `docs/reviews/combined-review.md`. After the verdict: Agent 1 fixes, then install `ready` build (backups first) and test (R1-R8 in the ready notes).

22. 2026-12-21: spinbot planning. Research (static, read-only, on the exe copy in `re-work`) goes to the user's Gemini Helium session, to save Claude tokens: `docs/handoff-prompts/gemini-spinbot-research.md`, output `docs/specs/spinbot-research.md`. Findings are tagged SEEN / INFERRED / GUESS; Agent 1 re-checks the five load-bearing claims and a read-only runtime probe confirms them in-game before any write. Earlier Ghidra auto-analysis ran out of memory (see bone-data-research.md). Agent 2 needed for the spin itself (writes game memory).

23. 2026-12-21: `hitman-internal` default branch `main` now holds the `ready` code (merge commit `25f61a87`, non-force). To refresh it after new work: in the SDK clone `git commit-tree <branch>^{tree} -p <branch> -p mine/main -m "..."` then `git push mine <commit>:refs/heads/main` (fetch `mine main` first). Feature branches still go up with `git push mine --all`.

24. 2026-12-21: Agent 2 combined review done (`docs/reviews/combined-review.md`): FIX THEN OK, 0 Critical/High, 1 Medium (C1 wrong stored gain at small FOV never deleted on a lost target), 7 Low. `ready` (`eca0163d`) `AimAssist.dll` installed for the test, backup `Retail\AimAssist.dll.bak-ui`. `ZHMModSDK.dll` not changed (no SDK diff between `ui` and `ready`). `aimassist.ini` has no `[gain]` yet, so the first run is a fresh start. Test conditions: FOV 15, no hand-edited ini, no F11 with the panel open. Next: Agent 1 fix prompt for C1, C2, C3 (C5 optional).

25. 2026-12-21: Gemini spin part A back (`docs/specs/spin-part-a.md`, static, unrun). Model facing lives on the linked entity at `[ZHitman5+0xC0]` (ZLinkedEntity, quaternion `+0x50`, world cache `+0x20`, dirty bit `0x80000` at `+0x6C`). `ZHitman5::FrameUpdate_Main` (`0x2e7bb0`, priority 0x3D) rewrites it every play-mode frame via `SetObjectToWorldMatrix` (`0xf47400`), so a spin must be applied after that call and undone or re-derived before the next one. Weakest: nothing after `0x2e7bb0` was shown not to rewrite it (`0x2e9e00` subcontrollers untraced), and the render sync timing is untraced. Not yet known: whether the ZHitman5 `0xC0` object has a parent, and whether camera/aim read this transform (part B). Next: run `gemini-spin-part-b.md`, then part C, then Agent 1 re-checks the load-bearing claims.

26. 2026-12-21: Gemini spin part B back (`docs/specs/spin-part-b.md`, static, unrun). Aim, throw and camera directions read the main camera, not the model, so the gimmick is possible. But walking (`0x6c8930` turn-angle), throw and weapon hand origins, a camera offset helper (`0x7372e0`), the `ZHitman5+0xbe8/+0xbf0` sync, attachments and bone hitboxes all read the model transform, so a spin left live through the frame would leak into them. NPC vision sensor seen reading position only (one unidentified full-matrix read at `0x4229a3`). Agent 0 inference: apply the spin as late as possible (around the skinning submit `0x11cf550`) and restore right after, instead of after `0x2e7bb0`; thread timing unknown. Next: part C, then Agent 1 re-checks load-bearing claims, then a read-only runtime probe.

27. 2026-12-21: Gemini spin part C back (`docs/specs/spin-part-c.md`, static, unrun). Verdict POSSIBLE WITH CAVEATS. Plan: no writes to the entity at all. Two MinHook detours (MinHook ships with the SDK, plugins can call it directly; neither function is in the SDK hook table): `ZLinkedEntity::BuildSkinningMatricesJob` (`0x11cf7d0`) marks "this is 47's body", `BuildSkinningMatrices` (`0xe72ee0`) then gets a thread_local copy of the pose with only bone 0's rotation yawed. Camera, aim, walking, hitboxes, saves never see it. Caveats: held and holstered items stay unspun (attachments aren't skinned); may run on a worker thread; needs gating off for pause, loading and cutscenes (no cutscene flag found). Five claims to re-check and a logging-only first probe are listed at the end of the file. Agent 0 decision: first Agent 1 task is the logging-only probe (pass-through detours, no pose changes). Agent 2 needed (detours on render functions) before the spin itself, and for the probe if it allocates or hooks in a non-trivial way.

28. 2026-12-21: spin probe prompt written: `docs/handoff-prompts/agent-1-spin-probe.md` (worktree `ZHMModSDK-headbone`, branch `spinprobe` off `ready`). Log-only: two pass-through MinHook detours (`0x11cf7d0`, `0xe72ee0`), enabled only while a checkbox in the AimAssist Advanced UI is ticked, ring buffer drained on the game thread, checks claims C1 to C5 from spin part C. No rotation yet. Agent 2: skipping for the probe unless the report shows allocation or locks on the render side; needed before the spin itself.

29. 2026-12-21: spin probe built by Agent 1 (`spinprobe` 2e872faf, off `ready`, BUILD OK, not run, local only; notes `docs/reviews/spin-probe-impl.md`, test script at its end). Correction to spin part C: `BuildSkinningMatrices` (`0xe72ee0`) takes 7 arguments, `pTransformBlock` is the 7th (game never writes slot 6); the real spin detour must forward all seven. Both patterns unique in the exe copy and rechecked at runtime before install. The first tick pins AimAssist.dll so a worker thread can't be left inside a detour on unload (reloading AimAssist after a tick in one session is untested). First tick freezes the game briefly. Cost box on: about 0.6 ns per skinning call, 16 ns for 47's two. Install on the user's word (backup `AimAssist.dll.bak-ready` first). Agent 2 skipped for the probe: pass-through, no writes, but note it patches game code via MinHook and pins the DLL.

30. 2026-12-21: spin probe (`spinprobe` 2e872faf) `AimAssist.dll` installed (game was not running, SHA-256 ca46a102...fb9b). Backup `Retail\mods\AimAssist.dll.bak-ready`. Rollback: copy the backup over `AimAssist.dll`. User runs the test script in `docs/reviews/spin-probe-impl.md` and sends the [SpinProbe] log lines.

31. 2026-12-21: spin probe run by the user, log in `docs/logs/2026-12-21-spinprobe-ZHMModLoader.log`. 22594 records, 0 faults, 0 dropped. `+0xC0` is the skinned entity (one job per frame in play, none while paused), bone 0 identity-like every time, first rig has one parent `-1` at bone 0, jobs run on worker threads, `m_bHasTail` 1 (231 bones), pause flag and loading stage behave. Not covered: call 1 (previous pose) never happened; the rig changed once (`0x1C1755F10`) and was not parent-checked because `+0xC0` kept the same address; cutscenes not identifiable from the log. Also not visible in the log: a save load (only two load sequences, both from the main menu round trip) and a disguise change. Treat both as untested until the user says.

32. 2026-12-21: spin spec drafted (`docs/specs/spin.md`), waiting for the user's OK. Skeleton-only spin with a Misc tab checkbox and speed slider, gain fixes C1-C3 first on the same branch, Agent 2 needed. Agent 0 found part C's bone 0 rotation would not move the body (`0xe71fd0` composes children from identity, not bone 0): rotate the root's direct children too.

33. 2026-12-21: user approved the spin spec and it was built (`spin` fdf092c3, off `spinprobe`, 6 commits, BUILD OK, pushed to `mine`, not installed, not run in the game). Notes: `docs/reviews/spin-impl.md`. C1 to C3 are in, compiled only. The turned pose and the real hooks pass an off-game test that runs the game's own skinning code (`tools/spin`). C2 differs from the review's suggestion: writing a setting in `~AimAssist` would deadlock on the mod loader's mutex. Next: Agent 2 review of `spinprobe..spin`, then install on the user's word (back up the probe build first), then the in-game steps in `docs/specs/spin.md`.

34. 2026-12-21: Agent 2 prompt for the spin build written (`docs/handoff-prompts/agent-2-spin.md`, diff `2e872faf..fdf092c3`), output `docs/reviews/spin.md`. Install waits for its verdict and the user's word.

35. 2026-12-21: user asked to test the spin before Agent 2 is done. `spin` fdf092c3 `AimAssist.dll` installed (SHA-256 1673a59d...acdb1), backup `Retail\mods\AimAssist.dll.bak-spinprobe`. Review still open, runs while the user is out.

36. 2026-12-21: user tested the spin in-game: works perfectly. User decided to skip the Agent 2 review of the spin branch (so the spin and C1 to C3 stay unreviewed).

37. 2026-12-21: new feature: ESP tracers (user request). Spec `docs/specs/tracers.md`, prompt `docs/handoff-prompts/agent-1-tracers.md`, branch `tracers` off `spin`. Agent 2 skipped: drawing only, on confirmed reads.

38. 2026-12-21: tracers built (`tracers` 5bef2c70, notes `docs/reviews/tracers-impl.md`) and installed (`AimAssist.dll` SHA-256 bfb27fa3...0002), backup `Retail\mods\AimAssist.dll.bak-spin`. Waiting for the user's in-game test.

39. 2026-12-21: menu cleanup requested (remove dump buttons and debug stuff). Prompt `docs/handoff-prompts/agent-1-ui-cleanup.md`, branch `ui-cleanup` off `tracers`. Agent 2 skipped: menu only, no hooks or memory access.

40. 2026-12-21: menu cleanup built (`ui-cleanup` 70194e65, off `tracers`, notes `docs/reviews/ui-cleanup-impl.md`) and installed by Agent 1 on the user's word (`AimAssist.dll` SHA-256 90473349...573c), backup `Retail\mods\AimAssist.dll.bak-tracers`. `ZHMModSDK.dll` not changed. Waiting for the user's in-game test.

41. 2026-12-21: new feature: anti-aim (user request): 47 looks down, with or without the spin. Spec `docs/specs/anti-aim.md`, prompt `docs/handoff-prompts/agent-1-anti-aim.md`, branch `anti-aim` off `ui-cleanup`. Agent 2 recommended: hook on/off handling changes and new map reads on render threads.

42. 2026-12-21: anti-aim (`anti-aim` 6c118f3b) installed on the user's word (`AimAssist.dll` SHA-256 d8907d25...d881), backup `Retail\mods\AimAssist.dll.bak-uicleanup` (90473349...). Agent 2 not run. Waiting for the in-game test.

43. 2026-12-21: anti-aim first run: both boxes "MinHook failed" (`MH_CreateHook` outer = 9, memory alloc). Look down still untested in game. Likely hooks created too late (inferred). Prompt `docs/handoff-prompts/agent-1-hook-fix.md`, branch `hook-fix` off `anti-aim`. Agent 2 recommended: hook lifetime and DLL pin timing change.

44. 2026-12-21: hook fix built (`hook-fix` 3e8be6b7, off `anti-aim`, notes `docs/reviews/hook-fix-impl.md`) and installed by Agent 1 on the user's word (`AimAssist.dll` SHA-256 69e157f7...1f09), backup `Retail\mods\AimAssist.dll.bak-antiaim` (d8907d25...). `ZHMModSDK.dll` not changed. Hooks are now created at mod load, and a MinHook failure can be retried. Agent 2 not run. Waiting for the in-game test (at least 5 launches).

45. 2026-12-22: performance pass built (`perf` fe64d6ff, off `hook-fix`, notes `docs/reviews/performance-impl.md`). Off-game, 300 NPCs, ESP + tracers + skeletons + aimbot: about 190 to 106 us per frame over both threads, same lines drawn. Spin and look down timed apart: under 1 us. `ZHMModSDK.dll` changed too (no empty UI submit). Both builds kept in `projects\hitman-aim\perf-builds`. Not installed, no in-game numbers yet. Agent 2 recommended: page checks in the bone reads and the SDK renderer changed.

46. 2026-12-22: user: look down works (47's head bends), no "MinHook failed". Covers the `hook-fix` build's main test; the user didn't say over how many launches. Next: Agent 2 review of `perf` (`3e8be6b7..fe64d6ff`, prompt `docs/handoff-prompts/agent-2-performance.md`), then install both DLLs on the user's word.

47. 2026-12-22: new feature: recoil control (user request): slider from no kick to a Desert Eagle kick, aimbot still hits the head, modes Always hit and Wait, built in one go. Spec `docs/specs/recoil.md`, prompt `docs/handoff-prompts/agent-1-recoil.md`, branch `recoil` off `perf`. Agent 2 needed (writes game memory, hooks); it can cover `perf` in the same pass.

48. 2026-12-22: recoil control built (`recoil` ff79c34d, off `perf`, notes `docs/reviews/recoil-impl.md`). BUILD OK, off-game tests pass (`tools/recoil` runs the game's own recoil and bullet direction code). Not installed, not run in the game. Desert Eagle values are the game's own (.50 AE magnums in the repository). Wait mode: clicks during one hold merge into one shot. `AimAssist.dll` SHA-256 40f40be2...63af. Next: Agent 2 review of `fe64d6ff..ff79c34d` (with `perf`), then install both DLLs on the user's word.

49. 2026-12-22: `recoil` ff79c34d installed by Agent 1 on the user's word, with `perf` in it: `AimAssist.dll` (SHA-256 40f40be2...63af) and `ZHMModSDK.dll` (2eb67b7a...34b8). Backups: `Retail\ZHMModSDK.dll.bak-hookfix` (fd60a655...), `Retail\mods\AimAssist.dll.bak-hookfix` (69e157f7...), `Retail\mods\aimassist.ini.bak-hookfix`. To go back, restore both DLLs. Agent 2 not run on `perf` or `recoil`. Waiting for the in-game test.

50. 2026-12-23: user tested everything and is happy with it, about 140 fps (peak 186) on an RTX 2060. No per-step recoil or performance results given. Next idea before wrapping up: a better-looking UI, previewed off game before it goes in. Brainstorming, nothing decided.

51. 2026-12-23: user picked a custom animated ImGui menu with a desktop preview (not a plain restyle, not a web menu). Spec drafted: `docs/specs/menu-redesign.md`, waiting for the user's OK.

52. 2026-12-23: menu split and desktop preview built (SDK branch `menu` off `recoil`, `Menu.h/.cpp` and `MenuWidgets.h/.cpp`; preview in `tools/menu-preview`, build with `build.bat <SDK worktree>`, then `out\menu_preview.exe`, `--shots <folder>` or `--test`). The old menu is still the one that draws in the game. Not installed. The SDK builds one UI frame per game frame at most, and text is sharp at any size. Differences from the old window: fixed size (no dragging the edges); no title bar, it's dragged by any empty part; UI scale resizes the whole window, tooltips and colour picker, not only the text; the colour number fields are inside the picker. Next: the user judges the look in the preview, then it gets wired in.

53. 2026-12-23: menu look, second round (user: no generic AI look, use the anti-slop rules). Cards replaced by one column of rows, accent only for "on", direction written into `docs/specs/menu-redesign.md`. Section "Recoil" is now "Weapon", "ESP on" is "ESP". Window 50 x 38.5 font sizes. Still only in the preview, look not approved, nothing installed. First round's screenshots: `tools/menu-preview/out/shots-before` (not in git).

54. 2026-12-24: user chose an automated off-game test lab as the next project (spec `docs/specs/test-lab.md`, prompt `docs/handoff-prompts/agent-1-test-lab.md`). Agent 1 is now Opus 5.6 on high (was 5.5 extra high). Agent 2 skipped for the lab: desktop tooling, nothing ships. The menu look is still not approved, and `perf` and `recoil` are still unreviewed.

55. 2026-12-24: test lab built (`tools/lab`, notes `docs/reviews/test-lab-impl.md`). `tools\lab\run.bat` runs every test plus 23 new aimbot and ESP scenes through the real DLL and a speed comparison, in about 90 s. All 39 pass on `menu` 2578b493. 51 of 51 planted bugs caught (`planted.py`). No mod bugs found. Two older tests (recoil, spin) failed at random on a busy PC, fixed. `menu` costs the same per frame as the installed `recoil` build, with the menu closed. Nothing installed. A green run does not replace the in-game test.

56. 2026-12-24: the test lab no longer depends on what the terminal has set. A run from the user's PowerShell had found no compiler (38 skipped). Three leftovers reproduce that: both a `PATH` and a `Path`, a PATH over about 7000 characters, a wrong `VSINSTALLDIR`. Which one it was is not known; that window's variables were never recorded. Visual Studio's setup now gets a clean environment, and all 39 pass with the three set at once. When nothing can run, the console says why.

57. 2026-12-25: test lab part two approved: nine stages, one Agent 1 session each, in order (`docs/specs/test-lab-roadmap.md`): coverage, gaps, memory checker, stress test, automatic bug planting, aim scores, scene pictures, results page, record and replay. Stage 1 prompt: `docs/handoff-prompts/agent-1-lab-coverage.md`. Agent 2 skipped until stage 9: desktop tooling, nothing ships. Launcher and own injector: not doing them.

58. 2026-12-26: user tested the current build, likes it, performance good. The menu look can wait for a later round. Next feature wanted, not planned or specced yet: chams. NPCs show green when visible, red when blocked by a wall, both colours changeable in the menu. User also wants to use more compute, including further work on the test lab.
59. 2026-12-26: user approved moving record and replay to the front of the lab work. Plan: recorder, replay, aim scores and scene pictures, then build chams and prove it in the lab only, then the user checks it in the game. Prompt: `docs/handoff-prompts/agent-1-lab-record.md` (branch `record` off `recoil`, separate `Recorder` mod). Agent 2 needed before install.
60. 2026-12-26: game recorder built, a separate read-only mod (`Mods/Recorder`, branch `record` at `1ba515c5`, off `ff79c34d`). F5 starts and stops, F6/F7/F8 mark an NPC visible, hidden or partly visible. It records camera, NPCs, bones, mouse and rays on three layers. Reader: `tools/lab/recording.py`. Two new lab suites, all 41 pass. Not installed, and the raycast has never run in the game: its layout comes from reading the exe. Next: Agent 2 review, install on the user's word, a 20-second test clip, then the recording session. All steps are in `docs/reviews/lab-record-impl.md`.

61. 2026-12-26: all mod code moved into this repo with its history (135 commits, `record` and `menu` merged).
Builds from here (BUILD OK) and passes the lab (41 of 41). The combined build is not installed or tested in-game.
The bone probe experiments (`bonememprobe`, `2`, `3`) and two early `aimassist` commits are still only in the SDK
clone on the PC. No license file yet.
62. 2026-12-26: Agent 2 review of the recorder is needed (new mod, input hook, raycasts never run in the game). Prompt: `docs/handoff-prompts/agent-2-lab-record.md`. Install waits for its verdict and the user's word.

63. 2026-12-26: recorder reviewed (`docs/reviews/lab-record.md`): OK to install for the 20-second test clip, with conditions. Nothing found that should crash the game, but the ray call has still never run in it. Before the full session: the reader has to report missing mouse input, marks far from the crosshair need a warning, install step 2 needs the right hash (`9ea8cfd6...fc93`), and the restart belongs in its own short recording. Next: install on the user's word, then the clip.
63. 2026-12-26: recorder review verdict: OK to install for the 20-second clip only. The user is away from the game. Fix prompt for findings 1 to 4: `docs/handoff-prompts/agent-1-lab-record-fixes.md`.

64. 2026-12-26: recorder review findings 1 to 4 fixed (`af5d749`, notes in `docs/reviews/lab-record-impl.md`, "Review fixes"). The reader reports missing, doubled or stuck mouse input, clips with too little turning, and marks over 3 degrees off (an estimate). The game shows the angle after a mark. From the exe: `ClearScene` runs on the same thread as the play-mode update, never during it, and stops those updates before the level goes down. Read, not run, so the restart is its own short recording at the end. `Recorder.dll` changed, only that message: SHA-256 `a45d814d...340b`. Not installed. No second review needed. Next: install on the user's word, then the 20-second clip.

65. 2026-12-26: recorder installed. `Recorder.dll` `a45d814d...340b` in `Retail\mods`, `[recorder]` above `[aimassist]` in `mods.ini`, backup `mods.ini.bak-recorder`. AimAssist and the SDK unchanged. Not started in the game yet. Next: check the log says `rays: ok`, then the 20-second test clip. Rollback: `docs/reviews/lab-record-impl.md`.

66. 2026-12-26: two tasks for while the user is away, can run side by side, each in its own worktree: lab coverage report (`docs/handoff-prompts/agent-1-lab-coverage.md`, updated for the new code layout) and chams research only, no spec (`docs/handoff-prompts/agent-2-chams-research.md`, Agent 2 as researcher by the user's choice).

67. 2026-12-27: lab coverage report done (`tools\lab\coverage.bat`, `docs/reviews/test-lab-coverage-impl.md`). AimAssist: 48% of 4,951 lines run inside the real DLL, 2% partly, 26% only in test programs, 25% never. Recorder: 34 of 997 never. Biggest gap: no test fires a shot with the aimbot locked. Open question for the user: delete the dead nudge test, probe window and actor type check (about 480 lines).
68. 2026-12-27: chams research done (`docs/research/chams.md`). Best route: the game's Instinct glow, one colour per NPC, about 85% (estimate), nothing run in the game. Unknown: fill or outline, menu colours, the second colour. Next: one in-game look at the glow, needs the user's OK to install anything.
69. 2026-12-27: recorder test clip passed (80 s, `2026-12-27_00-08-21-338.hmrec`). First run of the ray call in the game: no problem seen, rays 136 us a frame on average. Mouse matches the camera. Marks within 3 degrees: visible 7 of 7 joints reached, hidden 0 reached, on all three layers, so walls are detected; glass and bushes will show which layer to use. Three marks were over 3 degrees off and don't count. Next: the full session.

70. 2026-12-27: full recording session (167 s, `2026-12-27_00-11-16-020.hmrec`): 0 dropped, mouse matches, no problem seen. Marks within 3 degrees: 7 visible, 5 hidden, 0 partly. All hidden ones reach no joint. Visible ones reach 7 of 7, except one 3 of 7 and two 0 of 1 at 45 m (cause not known). Every mark reads the same on all three layers, so glass still doesn't say which layer to use. Next: a short clip with glass and partly covered marks, then the restart recording.

71. 2026-12-27: restart recording (48 s, `2026-12-27_00-19-13-509.hmrec`): restart while recording did not crash, 2 scenes, 0 dropped. One teleport and one camera jump in frame 1551, probably the restart (not checked). 3,664 head reads failed with `implausible offset`, not seen in the other recordings (cause not checked). Two marks read visible on `ACTOR_VISIBILITY` and blocked on `HERO_FIRE`, so 13 is the better "seen" check so far; glass still not tested. All three recordings are also copied to `projects\hitman-aim\recordings` (not in the repo). Recording stage done; next in the lab plan is replay.

72. 2026-12-27: replay prompt: `docs/handoff-prompts/agent-1-lab-replay.md`. No Agent 2: lab tools only. Checked in the restart clip: both people marked visible but blocked on `HERO_FIRE` were behind another NPC, not glass, so glass is still untested. The `implausible offset` reads are 4 NPCs after the restart. Open before chams: some visible marks at about 45 m read blocked.

73. 2026-12-27: lab replay built (stage 9 done, `docs/reviews/lab-replay-impl.md`). `tools\lab\replay.bat <clip>` plays a recording into the real DLL. Agent 1 reports `run.bat` 47 of 47, no mod change. Found, not fixed: the aimbot can delete a right gain when pressed during a fast mouse swing, or after 6 frames of slowly growing distance. Next in the approved order: aim scores, prompt `docs/handoff-prompts/agent-1-lab-scores.md`. Agent 2 skipped: lab tools only. A small chams glow test was suggested to the user, not decided.

74. 2026-12-28: aim scores built (stage 6 done, `docs/reviews/lab-scores-impl.md`). `tools\lab\scores.bat` plays 104 presses from the three recordings in two builds and says better, worse, the same or mixed. Agent 0 ran it: "the same" against the installed build. Baseline: on the head after 0.09 s, on it 94% of the time, next head after a kill 0.23 s, first press of a session 0.51 s. Head size is an assumption and no shot is fired. Found, not fixed: 6 of 104 presses end with the turn limit, and the stored gain is thrown away when pressing at another zoom. Open: whether the game shows the mouse 1 or 2 frames later; no stronger aim until then.
75. 2026-12-28: two tasks, can run side by side: scene pictures (stage 7, `docs/handoff-prompts/agent-1-lab-pictures.md`, Agent 2 skipped: lab only) and a chams glow probe as its own mod (`docs/handoff-prompts/agent-1-glow-probe.md`, Agent 2 needed: calls that change game state). Probe install waits for the review and the user's word.

76. 2026-12-28: chams glow probe built, a separate mod (`Mods/GlowProbe`, notes `docs/reviews/glow-probe-impl.md`). Num + gives the NPC at the crosshair glow type 24, 23 or 19 with the game's own calls, Num - puts NPCs back, Num * makes the type bright, Num / puts the colours back. BUILD OK, 73 checks on the exe's own code, never run in the game.

77. 2026-12-28: user skipped the Agent 2 review of the glow probe and had it installed. `GlowProbe.dll` `b55a3ed2...e240` in `Retail\mods`, `[glowprobe]` under `[aimassist]` in `mods.ini`, backup `mods.ini.bak-glowprobe`. Nothing else changed. Next: the in-game test in the notes. It decides whether chams use the glow. Rollback: put the backup back and delete the DLL.

78. 2026-12-28: first glow probe run (log `docs/logs/2026-12-28-glowprobe-ZHMModLoader.log`). The glow draws in the game, no flicker. Only the 6 NPCs pressed were changed, as built. User: the purple never showed through walls, so that is unresolved.

79. 2026-12-28: chams step 1 written: all NPCs, green seen, red blocked, on-screen labels to settle the wall question (`docs/specs/chams.md`, prompt `docs/handoff-prompts/agent-1-chams.md`). Menu colours and the move into AimAssist come after. The user tests first, Agent 2 reviews after.

80. 2026-12-28: user: Agent 1 runs Opus 5.6 on extra high (replaces "high" in entry 54).

81. 2026-12-28: chams step 1 built (`Mods/GlowProbe`, notes `docs/reviews/chams-impl.md`). Num + or F2 marks every living NPC within 100 m, nearest 40: type 23 green for seen, 24 red for blocked, with a text over each one. Nothing in the exe stops the glow at a wall, but the shader is not in the exe. BUILD OK, lab 55 of 55. Never run in the game.

82. 2026-12-28: `GlowProbe.dll` `bb45e4c6...8f23` installed over the first probe. Rollback: copy `glow-builds\b55a3ed2\GlowProbe.dll` back. Next: the 4-step test in the notes, then Agent 2 reviews.

83. 2026-12-28: chams step 1 tested (log `docs/logs/2026-12-28-chams1-ZHMModLoader.log`). Works, but the user wants the colour split by body part and changing at once. Behind a fountain it stayed red with part of the body showing, and switching took 1 to 2 s as felt. The log shows about 100 NPCs wanted and 40 marked. Open: whether the red body itself shows through walls without Instinct.

84. 2026-12-28: user confirmed the red glow shows through walls without Instinct. Next: split colour and instant change (prompt `docs/handoff-prompts/agent-1-chams-split.md`). It first checks whether the game's two-mark glow types can carry two colours. The current build is not sent to Agent 2, since its colour rule is being replaced.

85. 2026-12-28: chams split, stages A and B built (notes `docs/reviews/chams-split-impl.md`). The two-mark glow types cannot carry two colours. New way, not seen in the game: a hook on `DrawInstinct` draws our NPCs a second time in green over the red. BUILD OK, lab 55 of 55.

86. 2026-12-28: user had test build `c253da32` installed before the Agent 2 review. Rollback: copy `glow-builds\bb45e4c6\GlowProbe.dll` back. Next: the test of under 3 minutes in the notes.

87. 2026-12-28: Agent 2 prompt for the split colour chams: `docs/handoff-prompts/agent-2-chams-split.md`, output `docs/reviews/chams-split.md`.

88. 2026-12-28: Agent 2 reviewed the split build (`docs/reviews/chams-split.md`): OK to test, no Critical or High.

89. 2026-12-28: user ran the game (log `docs/logs/2026-12-28-split-ZHMModLoader.log`). Only the old chams (Num +) ran, no Num - test, so the split is still untested. Their screenshot shows an NPC fully hidden behind a black planter drawn green, labelled `23 seen`: the ray rule was wrong there (the ray probably passes through the planter, a guess).

90. 2026-12-28: split test passed in the game (log `docs/logs/2026-12-28-split2-ZHMModLoader.log`): red on the covered part, green on the rest, very responsive. User wants a slight distortion at the planters fixed. Their screenshots show small red specks on a visible torso; what they mean by distortion is being asked.

91. 2026-12-28: the distortion is static along the edges where green meets red (user circled it). Next: Agent 1 fixes it and makes the split the normal chams on F2 (prompt `docs/handoff-prompts/agent-1-chams-polish.md`).

92. 2026-12-28: user wants a much more modern menu, mixing two inspiration pictures (dark glass style; two columns with switches and a character panel on the right). Design session runs beside the chams work, preview only (prompt `docs/handoff-prompts/agent-ui-design.md`, pictures in `projects\hitman-aim\ui-inspo`, not in the repo). The one-column direction of `menu-redesign.md` is dropped.

93. 2026-12-28: used handoff prompts deleted from `docs/handoff-prompts` on the user's word. Kept: `agent-0.md` and `agent-ui-design.md`. Older entries that name a prompt: it is in git history.

94. 2026-12-28: the split is now the normal chams (`Mods/GlowProbe`, notes `docs/reviews/chams-polish-impl.md`). F2 or Num +, off at every start, nearest 62 NPCs. Edge static very likely from the game's upscaling, no clean fix. Build `b99cd929`, not installed, not reviewed.
95. 2026-12-29: menu look approved by the user (`docs/reviews/menu-design-impl.md`). Preview only.
96. 2026-12-29: user wants the new menu in the game. Prompt `docs/handoff-prompts/agent-1-menu-wire.md`: wire it into AimAssist, chams rows left out until chams move into AimAssist (separate task). Agent 2 skipped: menu code only, hooks unchanged.
97. 2026-12-29: new menu wired into AimAssist (notes `docs/reviews/menu-wire-impl.md`). The old tabs are gone, hooks unchanged, chams rows left out with `m_HasChams`. New lab suite `mod-menu` uses every control in the real DLL. Build `daf52e51` in `projects\hitman-aim\menu-builds`, not installed. Next: the user installs it and does the 5 minute test in the notes, with old against new menu timing. Then chams move into AimAssist.

98. 2026-12-29: new menu installed on the user's word. `AimAssist.dll` `DAF52E51...0783`, backups `Retail\mods\AimAssist.dll.bak-oldmenu` (`40F40BE2`) and `aimassist.ini.bak-oldmenu`. SDK, GlowProbe and Recorder unchanged. Not run in the game yet. The old-menu timing baseline was not taken.

99. 2026-12-29: user wants chams in the menu. Prompt `docs/handoff-prompts/agent-1-chams-menu.md`. Agent 2 needed before install (render hook, game memory writes).

100. 2026-12-29: chams moved into AimAssist (notes `docs/reviews/chams-menu-impl.md`): switch and two saved colours with opacity on the Visuals page, F2 and Num + stay in step, off at every start. The `GlowProbe` mod is gone from the repo, its tests run on `AimAssist.dll`. Also fixed: a reload of AimAssist used the deleted plugin object. Lab 53 of 53. Build `0d40bf82` in `projects\hitman-aim\menu-builds`, not installed, never run in the game. SDK clone `fbfbcd96`, on the user's OK: the mod list leaves `GlowProbe` out when its folder is gone. Agent 2 reviews before install. The install has to take `GlowProbe.dll` out of `Retail\mods`.

101. 2026-12-29: Agent 2 reviewed the chams in the menu and the split drawing (`docs/reviews/chams-menu.md`): OK to install `0d40bf82`, no Critical or High. Open: the cost on the graphics card in a crowd. Low, for a later round: on unload the hook can stay in (`ChamsSwitch::Stop` should unregister the update first), a hitch of about 32 ms at every switch on or off, a false yellow warning in a scene without glow settings. The 5 microseconds with chams off stay. New from the exe: unregistering an update waits for a running one. Next: install on the user's word, `GlowProbe.dll` has to go out with it.

102. 2026-12-29: chams in the menu installed on the user's word. `AimAssist.dll` `0D40BF82...6013`, `GlowProbe.dll` moved to `Retail\mods-disabled`, `[glowprobe]` out of `mods.ini`. Backups `.bak-chamsmenu` of the DLL, `aimassist.ini` and `mods.ini`. Rollback in `docs/reviews/chams-menu-impl.md`. Not run in the game yet.

103. 2026-12-29: user tested the chams in the menu: they work perfectly. Next feature: Active track (tracers coloured by whether the head is open; Off / Aimed / Everyone). Spec `docs/specs/active-track.md`. Agent 2 needed (new game ray call in AimAssist).

104. 2026-12-29: used handoff prompts deleted again on the user's word. Kept: `agent-0.md` and `agent-1-active-track.md` (not run yet). Older entries that name a prompt: it is in git history.

105. 2026-12-29: Active track built (notes `docs/reviews/active-track-impl.md`). Open = one game ray to the head on layer 13 (`ACTOR_VISIBILITY`), plus our own check for other NPCs' bodies, because that ray passes people. The recorder's `RayCaster` is compiled into both mods. No SDK change, no hook, no write to the game. Everyone costs about 0.2 ms a frame with 101 NPCs. Lab 58 of 58. Build `5ce2e257` in `projects\hitman-aim\menu-builds`, not installed, never run in the game. Unproven: glass, fences, the black planter. Next: Agent 2 reviews, then install on the user's word.

106. 2026-12-29: Agent 2 reviewed Active track (`docs/reviews/active-track.md`): OK to install `5ce2e257`, no Critical or High. Known gap, confirmed in the exe: behind something the game keeps no object for, a line says open, and the ray itself can't tell. The recordings show no clear case of it. For the next round: a second ray on layer 3 for clear heads, nothing hit = box colour; and in `SightTracker::Select` take only the first match for the locked NPC. Next: install on the user's word, then the test in `active-track-impl.md`, with the planter's colour written down.

107. 2026-12-30: Active track tested in the game and works ("everything works really well"); log has `[Track] rays: ok` and both open and hidden results. Installed `5ce2e257`; backups `AimAssist.dll.bak-activetrack`, `aimassist.ini.bak-activetrack`. Wanted next: a distance setting for chams, because of their cost. Spec `docs/specs/chams-range.md` (own Range slider, 5 to 100 m, no minimum), prompt `agent-1-chams-range.md`.

108. 2026-12-30: chams range built (notes `docs/reviews/chams-range-impl.md`). Slider under Chams, 5 to 100 m, saved as `range` under `[chams]`, back to 100 m with the UI reset. One game call per NPC that crosses the edge, none while the slider is held. No new hook or call, so no Agent 2 review. An NPC the game has its own glow on is now logged once, not each time it comes into range. The menu window is 2 font sizes taller, there was no room for the row. Lab 58 of 58. Build `e1d49007` in `projects\hitman-aim\menu-builds`, not installed, never run in the game. The gain in fps isn't known: under 32 coloured NPCs in view there are 2 extra drawings instead of 3. Next: install on the user's word, then the 6-step test in the notes with the fps at 100 m, 20 m and off.

109. 2026-12-30: chams range installed (`e1d49007`, backups `*.bak-chamsrange`) and tested in the game: "everything works perfectly". The fps at 100 m, 20 m and chams off was not reported.
