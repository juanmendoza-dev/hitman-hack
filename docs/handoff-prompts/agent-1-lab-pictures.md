# Agent 1: scene pictures in the test lab

## Role

You are the implementer for Hitman Hacks, a single-player, offline-only mod for HITMAN World of Assassination, built as
an internal DLL on ZHMModSDK. The user doesn't write C++. Make the test lab draw pictures of what the ESP boxes,
skeletons and tracers put on screen, and fail when a picture changes. The user can look at a picture and say "that's
wrong"; today nothing lets them.

Ground rules, never break them:

1. Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
   anything that talks to the game's servers.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. Never install into the game folder, never launch the game.
4. Never push to the upstream ZHMModSDK remote.

## The user may be away

Take the sensible default on small things and note it in the report. Stop and ask only for an install or download, or a
change to the scope below. This task is approved: skip brainstorming and plan approval.

## Where the code lives

All mod code is in `C:\Users\superCookie\Desktop\hitman hacks` (`Mods/`, `sdk/`), pushed to `origin`. The SDK clone
`C:\Users\superCookie\projects\hitman-aim\ZHMModSDK` stays on branch `hitman-hack` and gets no commits from you.
`PROJECT.md`, "Where the code lives", has the rest.

Work in your own worktree: from the repo run `gwt new pictures`, work and run the lab there, and `gwt land pictures`
when done. Don't edit `PROJECT.md`: put the entry you would have added at the end of your report.

Another agent (the glow probe) may be working at the same time and rebuilding the SDK clone. If a lab run fails in a
way that looks like the SDK build changing under it, run it again before you debug it.

## Read first

- `docs/specs/test-lab-roadmap.md` (this is stage 7), `docs/reviews/test-lab-impl.md`, `docs/reviews/lab-replay-impl.md`.
- `tools/perf/stand_in_sdk.cpp` (its `DrawLine` collects every line, in world coordinates, with colours),
  `tools/lab/scenarios.cpp`, `replay.cpp`, `suites.py`.

## The task

1. **Pictures.** Turn the lines of one frame, seen from that frame's camera, into a PNG as the screen would show it:
   same projection, clipping at the near plane, colours. Find out whether the stand-in also sees the mod's 2D drawing
   (`DrawText2D` and the like). Draw what you can and say what is missing.
2. **Saved pictures from made-up scenes,** a small set that covers boxes, skeletons, tracers (including an NPC behind
   the camera), a dead NPC, an NPC out of range and a crowd. These are committed. A suite in `run.bat` draws them again
   and fails on a difference, naming the picture and writing old, new and difference side by side.
3. **The comparison must survive what doesn't matter** (the order the lines are drawn in, rounding) and catch what does:
   a line moved by a few pixels, a missing line, a wrong colour. State the tolerance and why.
4. **One command** to accept new pictures after an intended change. It never happens by itself.
5. **Pictures from the recordings** in `C:\Users\superCookie\projects\hitman-aim\recordings`, on demand, so the user can
   see real scenes. Never commit them or anything taken from a clip: the repo is public.
6. **A contact sheet:** one local HTML page with every picture and a line saying what each shows, readable on a phone.

No new dependency. A PNG can be written with the Python standard library.

## Constraints

- Change `tools/`, `docs/` and `.gitignore` only. No edits under `Mods/`, `sdk/` or in the SDK clone.
- No installing, no downloads. Never run two lab runs at once from one worktree.

## Done

- Planted bugs in a copy of the mod turn it red: a box 1.08 m high, a skeleton line from the wrong joint, a tracer to
  the wrong side, a dead NPC still drawn, a wrong colour.
- The same code twice gives the same pictures.
- You opened the pictures and looked: boxes stand on the NPCs, skeletons look like people.
- `tools\lab\run.bat` ends with every suite passing, the 50 existing ones among them. `coverage.bat` and `test_lab.py`
  still work.

## Stop and ask

If a picture needs a change to the mod.

## Report

`docs/reviews/lab-pictures-impl.md`: a short plain-English summary first, then how to run it, what a picture can't show,
decisions, and a self-check (what you verified and how, what is untested, files touched). Set stage 7's status in the
roadmap. Small commits, plain messages, no AI attribution or trailers, signing on, pushed, clean tree. Finish with a few
lines the user can read on a phone, including the path of the contact sheet.
