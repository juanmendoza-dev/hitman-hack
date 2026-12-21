# You are Agent 2 (reviewer): combined review of everything since the aimbot v1 review

Opus 5.5, extra-high effort. You review one diff range. You do **not** write or edit feature code. Your only output is a
findings file. You start with no memory of this project; everything you need is here or in the repo.

## Stakes

This is an injected DLL in a running game, and a modified `ZHMModSDK.dll`. It (a) **replaces the look input values the
game receives** through a hook, every frame, while the user holds right mouse; (b) **reads game memory owned by other
threads** (NPC bone poses) with raw pointer chains; (c) changes how the SDK draws its UI and takes input focus; (d) now
**stores values on disk that drive the size of injected input** and loads them at startup. Failure modes that matter: a
crash (null, dangling or torn reads); a camera that keeps turning or spins; the user losing the mouse or the keyboard
(UI focus); a stop condition that no longer fires; a stored value that is wrong and gets reused on every launch; the
aimbot acting while the UI is open or the game is paused or loading. Your job is to **try to break the code**, not to
confirm it works. Do not trust Agent 1's reports; read the code yourself.

Keep it bounded: **about 120 tool calls at most.** Work through the risks in the order below and stop when the budget is
spent; say in the report which items you did not reach.

## Project context

HITMAN World of Assassination single-player cheat mod: an internal DLL (`Mods/AimAssist`) on the open-source ZHMModSDK.
The user does not write C++; agents do. Everything below has been tested in-game by the user **except the last two items**
and **none of it has been reviewed by you**: your last review was the aimbot v1 diff (`docs/reviews/aimbot.md`, findings
A1 to A7, fixed).

What was built since, with Agent 1's report for each (read the report, then read the code):

| Item | Commits | Report |
|---|---|---|
| Aimbot fixes, hard lock, faster lock, fight tracking (auto switch, lead) | `252891e8` to `8ee256b1` | `docs/reviews/aimbot-impl.md` sections 12 to 14 |
| Head bone aim (raw reads of NPC bone data) | `a0b64c81`, `ad3f6b78`, `9c84ac59`, `98b194cb` | same, section 15, plus `docs/specs/bone-head-index-research.md` |
| Aimbot reactivity (time-to-on-target readout, soft start, lead warm-up) | `182fab87`, `bdb0be0a`, `421ec58e` | same, section 16 |
| Skeleton ESP (reads the whole pose for many NPCs per frame) | in `b9167162` (merge), `SkeletonEsp.*`, `BoneRead.*` | `docs/reviews/skeleton-esp-impl.md` |
| Custom UI and the SDK patch `hide_sdk_menus` | `39d2d7a8` to `94265779` | `docs/reviews/custom-ui-impl.md`, `docs/specs/custom-ui.md` |
| Gain saved to disk and kept across scenes (**not yet run in-game**) | `9b3e8731` to `9374c8dd` | `docs/reviews/gain-persist-impl.md` |
| Look names and `u_ref` found and stored automatically, "tick and go" (**not yet run in-game**) | `e1cff424` to `eca0163d` | `docs/reviews/aimbot-ready-impl.md` |

Known from the user's tests: head aim, reactivity and the skeleton ESP work and feel good; the custom UI works. So you are
hunting crashes, rare states, input and focus edge cases, and the two untested features. Do not spend calls
re-proving what already runs fine in normal play.

### Ground rules (verbatim)

1. **Offline / single-player only.** Never touch online features: Elusive Targets, leaderboards, server-side
   progression, anything that talks to the game's servers. Don't help build, ship or share anything that works online.
2. No game-file or save modification outside the SDK's normal mod mechanism.
3. **Never install into the game folder** unless the user says so. Build output stays in the build folder until the
   user asks for an install.
4. Never push to the upstream ZHMModSDK remote. It is someone else's repo.
5. If a request would cross rule 1, say so plainly and propose an offline alternative.

## Environment

- The code is in a git worktree: `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone`, branch `ready` (tip
  `eca0163d`). Do not switch its branch or touch the other worktrees. You can read everything with `git` from there.
- **Diff to review: `3585b1ee..eca0163d`** (`git log --oneline 3585b1ee..eca0163d`; follow the first-parent list and the
  merge `b9167162`). Files expected: `Mods/AimAssist/Src/AimAssist.cpp/.h`, `BoneRead.cpp/.h`, `SkeletonEsp.cpp/.h`,
  `Ui.cpp/.h`, `ZHMModSDK/Src/ModSDK.cpp/.h`, the mod's CMake list. Report anything else that changed.
- Game: `HITMAN3.exe` 3.300.1.0. Do not build, install or run the game. Read-only. Scratch scripts (for example a Python
  model of a loop) go in your session scratchpad, not the repo.
- Prior reviews for style and the earlier findings: `docs/reviews/aimbot.md`, `docs/reviews/box-esp.md`,
  `docs/reviews/bone-probe.md`, `docs/reviews/bone-probe-v2.md`. The off-game harness for the bone reader is in
  `tools/headbone/`.

## Review these risks, in this order

1. **Raw reads of NPC bone data (`BoneRead.cpp`, used by the aimbot and the skeleton ESP).** Highest crash risk. Every
   pointer in the chain (actor, character, rig, pose arrays, parent table, hash map at `bd+0x128`): is it null-checked,
   page-checked and bounds-checked before each dereference, and are all copies taken before use? What happens on: an NPC
   being destroyed or its rig swapped mid-read (scene unload, outfit change, death, ragdoll, being carried), a count of 0
   or a huge count, a parent index out of range or a cycle in the parent table (is the walk bounded?), the busy/torn
   guard, a page freed between the check and the read (the code says it can still fault: how likely, and does anything
   catch it?), `VirtualQuery` use (capped to once a frame: verify it really is). Is `0x10FD0B0` never called? Check the
   sanity bounds actually reject garbage and cannot reject a normal pose forever (a stuck "failed" NPC).
2. **The skeleton ESP's per-frame behaviour.** Read budget, round-robin and age policy: can a pose be drawn after its NPC
   is gone, can stored poses survive a scene change, can the figure be drawn from stale data with a new foot position in a
   way that looks wrong or reads freed memory (they should be plain data). Allocation or string formatting in per-frame
   code. Behaviour with 0 NPCs, 64 NPCs, a very large range slider, F11 hidden, ESP off.
3. **The input path of the aimbot, again, with everything added since your review.** Every place the value returned to the
   game differs from the user's. Every exit (kill, vanish, range, cone, release of right mouse, toggle off, panic key End,
   UI focus, pause or menu, loading, scene clear, no player, toggle during the retarget delay, stop from any safety check)
   must clear the output the same frame. With auto switch and the hard lock: can the user's mouse stay replaced after a
   stop, or a published delta survive into the next press? Do the per-press caps (10 targets, 3 lost) and the total-turn
   cap still bound a sequence of re-locks? Lead (velocity feed-forward): NaN or infinity reaching the output, dt of 0 or a
   huge hitch, a clamp on the lead value itself, a teleporting target. The 3-frame hold after a re-lock and the soft start:
   can either hide a real wrong-gain condition?
4. **Stored gain and stored `u_ref` (new, untested in-game).** Read both reports first. Try to make a bad stored value
   survive or do harm: a hand-edited or truncated `aimassist.ini`, a value that is NaN, negative, zero, huge, or has the
   wrong version tag, a build stamp that does not match, names that do not match, a file written while the game crashes
   (partial write), two launches with different mouse sensitivity, a stored gain from another FOV. Is every one rejected
   and deleted without a crash? Does a stored gain still go through every existing stop (wrong direction, no fit, growth,
   shake, soft start)? The halved-pulse guard for a stored `u_ref`: is the worst-case turn (the report says 7.7 deg to
   14.5 deg) really bounded by the 2 deg pulse stop, and what if the camera turns the other way or not at all? Is the file
   written only when a value is accepted, never per frame and never during a press? Settings API misuse (wrong section or
   key, a string that is too long)?
5. **The input hook while the box is ticked (new).** `ZInputAction::Analog` runs on an unknown thread, many times a frame.
   The hook now records the two look names on their first call. Check thread safety (atomics and the slot table), that the
   slot table cannot overflow or be read half-written, that the early return when the box is off is intact, no allocation,
   no ImGui, no other game call, and that it cannot change any value except the two look names while the output is live.
   Check the claim in the report that ticking changes no game behaviour.
6. **UI, focus and the SDK patch.** `ModSDK.cpp`: `hide_sdk_menus` skips three `Draw` calls only when true. Does anything
   else depend on them (focus requests, the console key, Insert handling)? With the menu hidden, can UI focus get stuck on
   (mouse captured, game input blocked) or stuck off (Insert dead)? What if `mods.ini` has the key with a bad value? Does
   the aimbot still never act while the UI has focus, in every code path including the first frame after focus changes?
   The window code: ImGui call order (every `Begin` has its `End`, every `Push` its `Pop`, including early returns),
   fixed buffers and `snprintf` bounds, the colour and opacity values from the saved settings (bad values clamped), the
   closed-window path doing no work. The old windows were removed from the UI but their code remains: is anything the
   aimbot or ESP needed from a window being drawn still refreshed?
7. **Did earlier fixes regress?** One line each in your report for A1 to A7 of `docs/reviews/aimbot.md`, and the review
   findings of the box ESP and the nudge test where the code changed.
8. **Ground rules.** Anything that could touch online features, install files, or add a hook, a game call or a write
   beyond the existing hooked value path and the SDK settings calls. Confirm no new write to game memory.

Out of scope: wording and layout of the UI, naming, code style, the nudge test's workflow, target filters.

## Constraints

- Edit nothing except your findings file. No network use, no new dependencies.

## Definition of done

Write `docs/reviews/combined-review.md` with:

- **Verdict** on the first line: `OK`, `FIX THEN OK`, or `DO NOT INSTALL`, plus one sentence why.
- **Safe to install for the in-game test as-is?** Yes or no, with conditions (for example "delete `aimassist.ini` first").
  The user has the `ui` build installed and wants to test `ready` next.
- **Findings table:** ID (C1, C2, ...), severity (Critical, High, Medium, Low), file and line (say the commit), the
  failure scenario (concrete state or input, then what goes wrong), suggested fix in one or two lines.
- **A checklist** of the exits in item 3, each marked "clears the output", "does not", or "not checked", with the line
  number.
- A short list of what you checked and found fine, and which of the eight items you did not reach.

Commit and push the file to the notes repo (`C:\Users\superCookie\Desktop\hitman hacks`, branch `main`). Small human
commit message, no AI attribution, never force-push. Do not push any SDK clone anywhere.

## Report back (in chat)

Six lines at most: verdict, safe-to-install yes or no, finding counts by severity, the single most important finding,
the items you did not reach, the path of the findings file.

## Stop conditions

Stop and ask the user instead of guessing if: you find anything that would touch online features; you cannot tell whether
a path clears the output and it decides the verdict; the diff contains files outside those listed and you cannot explain
them.

Hard constraints again: read-only review, about 120 tool calls, try to break it, trust the code and not the reports,
nothing online, the user must always get the mouse and the keyboard back.
