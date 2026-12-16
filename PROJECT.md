# Hitman Hacks

## What this project is

A single-player-only cheat / aim-assist mod for **HITMAN 3** (World of Assassination trilogy, Steam), built as an
internal DLL mod on top of the open-source **ZHMModSDK** (a C++ mod loader and SDK for HITMAN 3).

- The user does not write C++. All code is written by Claude agents ("vibe coded"), reviewed by another agent,
  and tested in-game by the user.
- Target features (decided by the user 2026-12-15): (1) an **aimbot**, head only (not a soft aim assist);
  (2) a **box ESP** that draws a highlighted box around every nearby NPC. Both offline only. Both must be
  efficient: performance is a stated goal, expect many iterations. Anything beyond these two is not decided.
- Nothing is implemented yet. We are in the planning phase.

### Ground rules

- **Offline / single-player only.** The mod must never touch online features: Elusive Targets, leaderboards,
  server-side progression, or anything that talks to the game's servers.
- Don't ship or share anything that works online.
- No game-file or save modification outside the SDK's normal mod mechanism.
- Never install into the game folder without the user saying so. Build output stays in the project's build folder
  until the user asks for an install.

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
- Mod code lives in the SDK clone (private fork of ZHMModSDK), pinned to base commit `a3e3621f` (matches the
  installed game 3.300.0.0). Specs, reviews and tools stay in this repo. Not a submodule.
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

## Environment (as of 2026-12-15)

- OS: Windows 11. Editor: VS Code. Compiler: Visual Studio 2026 Community (MSVC 14.50, Windows SDK 10.0.26100).
- Game: `C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3` (D3D12 build, `Retail\HITMAN3.exe`).
- SDK clone: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK` on local branch `aimassist`
  (to be moved or replaced; the upstream remote is someone else's repo and must not be pushed to).
- Build: `build-aim.bat` in the SDK clone (CMake preset `x64-Release`, vcpkg dependencies; slow first build).
  First full build passed 2026-12-16 on branch `probe`. The SDK also needs Rust **nightly** (rustup installed via
  winget, nightly toolchain added). Run the build with `RUSTUP_TOOLCHAIN=nightly` set, or the Rust header step
  fails on stable. Details: `docs/reviews/actor-camera-probe-impl.md`, section 1.
- GitHub: the `gh` login token is invalid. The user must run `gh auth login` before anything can be pushed.
- Disk: about 25 GB free on C:. The vcpkg dependency build is large.

## First task for Agent 0: verify the SDK matches the installed game

The SDK finds functions in `HITMAN3.exe` by byte patterns and hard-coded layouts, and its README says it breaks
after game updates. Before planning features, confirm that the SDK source in the clone matches the game version
installed here:

1. Record the installed game build (file version, size, SHA-256 of `HITMAN3.exe`, Steam build id).
2. Find which game version the SDK's latest release and source target.
3. Check the SDK's signatures and patterns against the installed `HITMAN3.exe`. Report matches and misses.
4. Write the result to `docs/version-check.md` and say clearly whether the SDK is usable as-is.
