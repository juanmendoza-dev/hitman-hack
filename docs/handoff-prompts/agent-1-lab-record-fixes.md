# Agent 1: fix the recorder review findings

## Role

You are the implementer for Hitman Hacks, a single-player, offline-only mod for HITMAN World of Assassination. Agent 2
reviewed the game recorder and cleared it for a 20-second test clip only. Fix what stands between it and the full
8-minute session. That session costs the user real time, and the test lab will treat the file as the truth about the
game, so a bad recording that passes the reader is as harmful as a crash.

Ground rules, never break them:

1. Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
   anything that talks to the game's servers.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. Never install into the game folder.
4. Never push to the upstream ZHMModSDK remote (`origin` in the SDK clone).

## The user is away

Take the sensible default and note it in the report. Stop and ask only for an install or download, or a change of scope.
This task is approved: skip brainstorming and plan approval.

## Read first

`docs/reviews/lab-record.md` (the findings, with file and line), `docs/reviews/lab-record-impl.md`, and "Where the code
lives" in `PROJECT.md`. All source is in this repo. Build with `build-aim.bat`; lab is `tools\lab\run.bat` (never two
runs at once). Exe copy: `C:\Users\superCookie\projects\hitman-aim\re-work\HITMAN3.exe`.

## The task

1. **Finding 1, missing mouse.** `recording.py` must report a PROBLEM for playing frames with no look reads, more than
   one read in a frame, and values that stay 0 although read. A clip too short to compare must not count as good. The
   reviewer's case (mouse values and read counts set to 0) has to fail.
2. **Finding 2, wrong person marked.** The reader warns on a mark more than about 3 degrees off the crosshair (the 3 is
   an estimate, say so). Show the angle in the in-game message after a mark, and flag a far-off one there too.
3. **Finding 3, old hash.** Correct the install steps after your final build.
4. **Finding 4, restart and level load.** Try to prove from the exe copy which thread runs `ClearScene` and whether
   15 updates is enough. If you can't prove it, make it not matter: prefer a rule that fails safe, for example stopping
   the recording at a clear and not reading again until the user presses F5. If the restart step no longer fits, change
   the session script. Say what was proven and what is still assumed.
5. **Finding 9, pause and load marks** only if it is small.

Findings 5 to 8: no change needed. Note any you touch.

## Constraints

- Change `Mods/Recorder`, `tools/`, `docs/`, `PROJECT.md`. Not `Mods/AimAssist`, not the SDK patch.
- The recorder stays read only: no writes to game memory, no changed input.
- The user may record the test clip with the current DLL (`9ea8cfd6...`) before you finish. The new reader must still
  read that file. If you change the format, bump the version and keep reading version 1.

## Done

- `build-aim.bat` says BUILD OK and the lab passes. Every new check is turned red by a planted bug.
- `docs/reviews/lab-record-impl.md` updated: a short "Review fixes" section per finding, the new hash, the session
  script.
- **Self-check:** null checks, loop bounds, nothing read after a clear, no allocation per frame, files within scope.
- Say plainly whether the recorder DLL changed, and whether Agent 2 should look again: yes if you touched when the game
  is read, the rays or the input detour.
- Add a `PROJECT.md` entry. Small commits, human messages, no AI attribution or trailers, signing on, clean tree, pushed.
  Finish with a few lines the user can read on a phone.

Offline only, read only, never install into the game folder.
