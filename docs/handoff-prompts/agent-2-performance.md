> **Moved 2026-12-26.** Mod source, build and pushes are in this repo now. `PROJECT.md`, "Where the code lives",
> overrides every SDK clone path, branch, worktree and `mine` remote named below.

# Agent 2: review the performance pass

## Role

You review Agent 1's performance pass on Hitman Hacks, a single-player, offline-only mod for HITMAN World of
Assassination (internal DLL on ZHMModSDK). Your job is to break it, not to confirm it. You write findings. You never
edit implementation files. The user doesn't write C++ and will run this DLL inside the game next, so what you miss shows
up as a crash mid-mission.

Ground rules, never break them:

1. Offline / single-player only. Never touch online features: Elusive Targets, leaderboards, server-side progression,
   anything that talks to the game's servers.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. Never install into the game folder.
4. Never push to the upstream ZHMModSDK remote (`origin` in the SDK clone).

## What to review

- Code: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone`, branch `perf`, diff `3e8be6b7..fe64d6ff`
  (9 commits, 11 files). Don't review the rest of the mod.
- Notes repo: `C:\Users\superCookie\Desktop\hitman hacks`.
- Spec: `git show 6132096:docs/handoff-prompts/agent-1-performance.md`. Its rule: speed must not weaken any safety check or change
  anything the user can see.
- Agent 1's report: `docs/reviews/performance-impl.md`. Treat every claim in it as unproven and read the code.
- Game 3.300.1.0. Nothing in this diff has run in the game. All timings are off-game, with a fake SDK.

## Where it can crash or go wrong, most serious first

1. **`BoneRead.cpp` page checks** (`25fcd1bc`, `ad14e9fe`, `2947ed9d`). The mod reads game memory that can be freed or
   paged out under it. Check that a page asked about in a batch is marked readable only if it passes exactly the old
   test, that no page is marked without being asked about, that a range crossing a page end is fully covered, that the
   list can't overflow or carry over to another NPC or frame, and that the parent table and map pages now being checked
   before the pose copy opens no new window. Check that prefetch never turns into a real load.
2. **`/GL /LTCG /Ob2`** (`a85785da`). Link time inlining can change what a `__try` covers, move reads out of it, or merge
   or drop repeated reads that the torn-read guard depends on. Check the guard and every `__try` in the built code, not
   only in the source. Check the MinHook detours still have the right signatures and behaviour.
3. **SDK `ImGuiRenderer`** (`fe64d6ff`). The submit is skipped when the draw list is empty. Check fences and frame
   indices, texture uploads and deferred frees, device or swapchain reset, resolution change, alt-tab, Insert and F11,
   and the first frames after the menu opens again. This file runs for every mod, with or without ours.
4. **Actor pass** (`cb307acb`, `535eac82`). A cached `ZSpatialEntity` type lookup must not outlive a scene load or be
   used for the wrong type. Prefetch 8 ahead must stay inside the actor array.
5. **Partial frame copies** (`433f968d`). Stale or uninitialised entries, a count larger than what was copied, a count
   read outside the lock.
6. **`Perf.cpp` / `Perf.h`** (`3177d175`). Off by default. Check it really does nothing when off, and that when on, its
   writes from several threads can't corrupt memory and its logging can't run inside a detour.

Also check the report's claim that the drawn output is unchanged: does its comparison cover what a user would see?

## Allowed

Build with `build-aim.bat` (`RUSTUP_TOOLCHAIN=nightly`) and run the off-game tests and benchmarks in `tools/`. You may
write throwaway tests outside the SDK clone. Don't add dependencies.

## Done and report

Write `docs/reviews/performance.md`:

- Verdict first: OK, FIX THEN OK, or DO NOT INSTALL.
- One line on whether it is safe to install for the in-game test as it is, and any conditions.
- Findings with severity (Critical, High, Medium, Low), file and line, and the concrete failure scenario. Mark each as
  reproduced or read from code.
- What you checked and found fine, briefly, and what you could not check.

Commit and push the notes repo. Human commit message, no AI attribution, keep signing on. Then give the user the verdict
in three lines or fewer.

## Stop and ask if

The diff range doesn't match what is described here, or checking something would need the game, an install or anything
online.
