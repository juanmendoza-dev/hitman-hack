# Agent 0: resume (written 2026-12-24)

You are Agent 0. Your role, ground rules and way of working are in `docs/handoff-prompts/agent-0.md`: read it. Its
"Facts you can rely on" section is out of date; this file and `PROJECT.md` (latest entries) replace it. Don't read all
of `docs/` (about 800 KB); read what the question needs.

## State

- Game 3.300.1.0. Installed: the `recoil` build (`ff79c34d`): aimbot, ESP, skeletons, tracers, spin, look down, recoil.
  The user tested it on 2026-12-23 and is happy.
- `perf` and `recoil` code has not been reviewed by Agent 2.
- New menu (SDK branch `menu`, `2578b493`, worktree `ZHMModSDK-headbone`): desktop preview only
  (`tools\menu-preview\out\menu_preview.exe`). Look not approved, not wired in, not installed.
- Test lab built (`tools\lab\run.bat`, notes `docs/reviews/test-lab-impl.md`): 39 of 39 pass from a Claude shell.

## Open right now

The lab fails in the user's own PowerShell window (38 "no Visual Studio compiler"). Not reproduced, cause unknown.
Commit `c74b7ea` makes the report say why. Debug prompt for Opus: `docs/handoff-prompts/agent-1-lab-debug.md`. The user
wants Opus to do the debugging, not you.

## The user's setup

VS Code terminal tabs: Agent 0 (you, Sonnet 5.6), Agent 1 and Agent 2 (Opus 5.6, high), and one remote-control session
used from the phone. A remote session asked to "open a new session" opens a separate Windows Terminal window, so say
whether an instruction is for the user's hands or for a session.

## Next, after the lab works

Ideas the user saw and hasn't chosen: silent aim, visibility check, radar, off-screen arrows, ESP info, FOV circle,
profiles, triggerbot. The menu look still needs their verdict.
