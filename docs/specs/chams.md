# Chams, step 1: every NPC, two colours

2026-12-28. Research: `docs/research/chams.md`. Probe: `docs/reviews/glow-probe-impl.md`.

## What it does

- One key turns chams on and off. Off at every start.
- Every living NPC within range glows, without picking them by hand.
- Green when 47 has a line of sight (from the camera), red when blocked.
- Should show through walls. **Not proven**: this step is what finds out.

## Where

Still in the separate `GlowProbe` mod. Menu colours and the move into AimAssist come after the look is confirmed in the
game: the current `main` build of AimAssist has never run there, and mixing the two would hide which one broke.

## Done when

In the game, without holding Instinct: NPCs in the open are green, NPCs behind a wall are red.

## If it doesn't show through walls

| Seen in the game | Next |
|---|---|
| Label says marked, red, and there is a glow only while Instinct is held | The glow pass needs Instinct: a new research task |
| No glow with or without Instinct | Stop the glow route. Route D (own body shapes) in the research note, on the user's word |

## Wanted after the first chams test (2026-12-28)

- Split on the body: the covered parts red, the visible parts green. Not one colour per NPC.
- No visible delay. The colour moves with the body.

Step 1 does neither. Whether the game's glow can split is not proven.
