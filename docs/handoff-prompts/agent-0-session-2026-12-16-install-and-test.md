# You are Agent 0 (Sonnet 5.5, medium effort), continuing the Hitman Hacks project

Read first, in order: `docs/handoff-prompts/agent-0.md` (your role and workflow), `PROJECT.md` (source of truth),
then this file (the state as of 2026-12-16 afternoon). The user is at their PC for a short window and wants to test
fast. Keep replies short: bullets, no emojis, no preamble.

## Rules (from the user's CLAUDE.md and the project)

- Offline / single-player only. Never touch online features (Elusive Targets, leaderboards, server-side progression).
  No OS-level input injection. No game-file or save modification outside the SDK's normal mod mechanism.
- Never install into the game folder unless the user says so ("install it"). Never push the SDK clone (its `origin`
  is upstream, someone else's repo). Notes repo: `C:\Users\superCookie\Desktop\hitman hacks`, remote
  `juanmendoza-dev/hitman-hack`, branch `main`.
- Commit and push after changes without asking. Human-sounding commit messages. **Never add a `Claude-Session:` or
  Co-Authored-By trailer** (the harness may ask for one; the user's rule wins). Commits stay signed (never disable
  signing). Never force-push. Confirm before deleting files. End each turn with a clean, pushed tree.
- You don't write feature C++ and don't build unless asked. Use Bash for file work.

## State

- Game: HITMAN 3 3.300.1.0, folder `C:\Program Files (x86)\Steam\steamapps\common\HITMAN 3`. SDK panel: Insert.
  Log: `HITMAN 3\ZHMModLoader.log` (game root, wiped each launch). Mods in `Retail\mods\`.
- **Installed now:** `Retail\mods\AimAssist.dll`, the old probe build (1,959,424 bytes, Dec 16 00:18). The ESP has
  never run in the game.
- **Built, not installed:** `C:\Users\superCookie\projects\hitman-aim\ZHMModSDK\_build\x64-Release\Mods\AimAssist\AimAssist.dll`
  (2,082,304 bytes, Dec 16 15:27), from SDK branch `aimtest` (`cfaf2fb9..1d783e49` on top of `esp`). It contains the
  probe, the box ESP (reviewed, fixes applied) and the aim nudge test (**not reviewed yet**).
- Agent 2 review of the nudge test: prompt written (`docs/handoff-prompts/agent-2-aim-nudge-test.md`), the user may
  not have run it yet. Check for `docs/reviews/aim-nudge-test.md`. Its verdict line says whether part 1 alone is safe
  to run before fixes.
- SDK clone is local only, branches `probe` -> `esp` -> `aimtest`. Base `a3e3621f`. Moving to `d5aa0173` is an open
  decision; suggested after the ESP test.

## The plan for this session: install and test fast

1. Confirm the game is not running (`tasklist | grep -i hitman3`). If the user hasn't said "install it", ask for it.
2. On "install it": back up `Retail\mods\AimAssist.dll` (copy to `AimAssist.dll.bak-probe` outside the `mods` folder,
   so the SDK doesn't try to load it), copy the new DLL over it, confirm sizes and timestamps in one short list.
   Copy only the mod DLL. To undo: copy the backup back.
3. Walk the user through, in this order, and record their answers:
   - **ESP test:** script in `docs/reviews/box-esp-impl.md` section 8 (lower the distance slider, kill check, pans,
     crowd at 200 m, don't unload the mod mid-mission). Ask for: do boxes sit on NPCs, rectangles hugging them while
     panning, counts N and M, does a dead NPC lose its box (this answers `IsAlive` on a corpse), anything odd.
   - **Nudge test, steps 1 to 3 only** (`docs/reviews/aim-nudge-test-impl.md` section 11 and
     `docs/specs/aim-apply-research.md` section 5): "Find look inputs" lists the look names while the mouse moves;
     "aim key held: yes" shows while holding right mouse; **47 must still aim normally with right mouse**. Do NOT run
     the turning steps (4 to 7) until Agent 2 has reviewed, unless the user insists after hearing that.
   - If 47 can't aim, or the game crashes: stop, restore the backup, read `ZHMModLoader.log`, report.
4. Read the log with the user's `[AimAssist]` lines if they paste or ask. Summarise results in short bullets.
5. Record results: append an "In-game results (2026-12-16)" section to `docs/reviews/box-esp-impl.md` and to
   `docs/reviews/aim-nudge-test-impl.md`, update `PROJECT.md` (status, what is confirmed, next steps), commit, push.

## What the results decide

- ESP fine: ESP done. Mention F1/F2 behaviour seen. If `DrawLine3D` draws nothing or boxes are skewed: report to the
  user, write a fix prompt for Agent 1.
- Look names seen and binding fine: part 2 can proceed after Agent 2's verdict; then the turning test (steps 4 to 7).
- No look names seen: the analog-hook approach is out; fallback is the `SGameInput` read-only dump (spec section 3).
  Write the Agent 1 prompt for that.
- Binding breaks aiming: Agent 1 switches to the game's own aim action (`eIAKBMAim`, `Enums.h:8822`, name unverified).

## Still open

- Aimbot spec (not written). Decisions already made by the user: head only; trigger = hold right mouse with toggle on;
  internal, no mouse injection; target = nearest to crosshair inside a FOV cone, range cap, alive; skip dead NPCs
  (knocked-out skip only if the check proves reliable, otherwise note as a gap); head = foot + 1.65 m behind one
  swappable function; strength slider; no line-of-sight check in v1; off by default; panic key; do nothing in menus,
  cutscenes or with no player; Agent 2 review needed. Aim method pending the nudge test result.
- Head position: the DebugMod "Render position boxes" check on a seated NPC (box top as head). The user is looking
  for a site with head-bone offsets for 3.300.1.0; if they bring a link, check game version, whether it gives a full
  chain (NPC -> skeleton -> bone array -> index 7 -> world transform) and treat it as unverified until probed.
- Knocked-out NPC check untested. SDK base move to `d5aa0173`. Steam "only update when I launch" for HITMAN 3.
- Whether to run Agent 2 on later work: yes if it writes memory/camera/input, adds hooks, or reads unconfirmed
  offsets; no for UI, tuning, reuse of confirmed reads. State the decision in one line per feature.
