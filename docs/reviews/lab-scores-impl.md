# Aim scores: implementation notes

Task: `docs/handoff-prompts/agent-1-lab-scores.md`. Stage 6 of `docs/specs/test-lab-roadmap.md`.

## Summary

- **One command grades the aimbot on your recordings: `tools\lab\scores.bat`.** It compares the code as it is now with the build in the game folder and ends with
  a verdict: better, worse, the same or mixed. About a minute.
- **Today the verdict is "the same".** The aim hasn't changed since the installed build. Every score of all 104 presses is identical.
- **The installed build is on the head after 0.09 s** in a typical press, and then on it 94% of the time. The first press of a session takes 0.51 s, because it
  measures the camera first. After a kill the next head takes 0.23 s.
- **A worse aim is noticed.** I made the aim slow, overshooting and 20 cm low in copies of the mod. Each one is called worse, in the measure that belongs to it.
- **"On the head" is not "hit".** No shot is fired. The head's size (10 cm around its middle) is an assumption, and the NPCs don't react.
- **`run.bat`: all 50 pass,** the 47 from before and 3 new ones. **The mod wasn't changed,** nothing was installed.
- **Worth a look, not fixed:** 6 of 104 presses end because the mod turned further than it allows itself, mostly while 47 moves past somebody. One of your own two
  presses lost its stored gain because of the zoom. See "What the scores show".

## How to run it

| Command | What it does |
|---|---|
| `tools\lab\scores.bat` | The code as it is now against the build in the game folder (`311ac38b`) |
| `tools\lab\scores.bat --base <commit>` | Against another commit. The oldest one tried that works is `bd5dd72` (2026-12-21) |
| `tools\lab\scores.bat --clips <folder>` | Other recordings |
| `python -I tools\lab\planted_scores.py` | Makes the aim worse in three ways and checks that each is noticed, a minute and a half |

Every run writes all presses with all their numbers to `tools\lab\out\scores\report.md`. It isn't in the repo, like the recordings.

## What is compared

- **104 presses:** your own 2, and one every 2.5 s, held for 1.7 s. They come from the recording alone, never from what a build does.
- **Left out: 17,** and the command says why: 9 with a pause or loading in it, 3 with a cutscene camera, 2 cut off by the end of the recording, 2 during a press of
  your own, 1 in which the zoom changes.
- **Every press is played alone,** in a fresh start of the mod, with one second before it. If a build throws its gain away in one press, the next one doesn't notice.
- **Three situations, never added up:**
  - *Gain known:* the mod has the right gain, as in most presses of a session. In your own two it has the gain from your ini.
  - *No gain yet:* the first press of a session. The mod measures first.
  - *Target killed:* whoever was nearest to the crosshair dies 0.8 s into the press. Staged, because only two NPCs die in the recordings.
- The command stops if two builds don't start a press with the same camera.

## What each score means

Times count from the press, or from when somebody first came within reach if that was later. Within reach is the mod's own rule: 15 degrees, 1.5 to 50 m, and not beside the line from the camera to 47.

| Score | Unit | Meaning | Counts from |
|---|---|---|---|
| First on the head after | s | The crosshair is on a head for the first time | 0.025 s |
| Stays on it after | s | The start of the first 0.2 s without a break on the same head | 0.025 s |
| Overshoot past the middle | cm | How far it went past the middle of the first head, in the direction it came from, until it stayed | 3 cm |
| On the head while locked | % | Share of the time in which the mod had a target | 3 points |
| On the head while pressed | % | Share of the time since somebody was within reach | 3 points |
| Off the middle once settled | cm | Half of the time it was nearer than this, from 0.2 s after a lock on | 1 cm |
| Next head after a kill | s | From the death to being on somebody else's head. Only if somebody else was near | 0.025 s |
| Never got there | presses | Somebody was within reach and the crosshair was on no head at all | 1 press |
| Stopped by itself | presses | The mod ended the lock while the button was held | 1 press |
| Threw its gain away | presses | It had a gain and dropped it | 1 press |

**On the head** means that the crosshair's line passes within 10 cm of the middle of the head. As an angle that is 1.1 degrees at 5 m, 0.57 at 10 m, 0.11 at 50 m.

- The 10 cm is an assumption. `docs/specs/head-position-research.md` takes a head as about 20 cm across. It isn't from the game's data.
- The middle of the head is the recorded head joint plus 6 cm, which is also where the mod aims by default. If that is wrong, the scores don't show it.
- With 7.5 or 12.5 cm the typical press is still on the head after 0.09 to 0.10 s and 94 to 95% of the time, and the slow and the overshooting copy still score worse.

## How the verdict is made

1. **Press by press.** Each press is compared with the same press in the other build. No averages, so one very bad press can neither hide nor decide.
2. **Small differences don't count.** The limits are in the table above. They come from a test: the same build, with the button pressed 1 or 2 frames later or its gain
   1% off. That should mean nothing, and 99 of 100 values moved by less than the limit.
3. **A measure is better or worse** when more than 1 press in 15 changed (7 of 104), at least 3, and one direction has 3 times as many as the other. If not, it is mixed.
   For things that shouldn't happen (never got there, stopped, gain thrown away) 3 presses are enough.
4. **If measures disagree,** each press is weighed first: its largest gain against its largest loss, counted in limits. Then the presses are counted, 3 to 1 again.
5. **Better needs a clean win.** One situation that is mixed or worse, or a single extra failure, turns "better" into "mixed". Worse in one situation and mixed in another is "worse".
6. **If the builds go for different people** in more than 1 press in 10, it is mixed at best. Below that those presses are left out, except for failures, and counted in a note.

**Not every press has every number.** A build that stops early has no settled aim, and so no number there. Such presses can't be compared in that measure and could make a broken build look good in it. The command
says how many there are and which build has none. The overshooting copy has no settled number in 36 presses in which the good build has one.

The 5 largest changes are always listed with recording, time and frame, failures first, also when the verdict is "the same".

**The test of the limits,** with five changes that should mean nothing. The limits were set with the first three, the last two were tried afterwards and nothing was adjusted to them:

| Change | 1 frame | 2 frames |
|---|---|---|
| Button pressed 1 frame later | the same | the same |
| 2 frames later | the same | mixed |
| Gain 1% smaller | the same | the same |
| 3 frames later (new) | the same | mixed |
| Gain 1% larger (new) | the same | better: 7 presses overshoot less |

So the verdict at 1 frame holds, and the one at 2 frames alone would not. There is no random noise: the same build gives the same bytes every time. The limits are about how much a tiny
difference in timing can move a press.

## The mouse 1 or 2 frames later

The camera model shows mouse input 1 frame later, fitted to these recordings. An older log from the game said 2. So everything is scored twice, and the last line says
whether the verdict holds:

- the same in both: said so,
- different: "but not certain",
- better in one and worse in the other: "but DON'T RELY ON IT".

At 2 frames the scores are more jumpy. The installed build then overshoots by 8 cm in a typical press and throws its gain away in 6 presses instead of 1. Three of the five meaningless
changes gave something else than "the same" there, so "not certain" can be a false alarm. Which of the two is right matters for the aimbot, and only the game can tell.

## Baseline: the installed build, 2026-12-28

Typical press / 1 press in 10 is as bad as this or worse. The mouse shows 1 frame later. The code as it is now has the same numbers.

| Gain known | Clip `00-08-21` | Clip `00-11-16` | Clip `00-19-13` |
|---|---|---|---|
| First on the head after | 0.07 s / 0.18 s | 0.10 s / 0.14 s | 0.08 s / 0.12 s |
| Stays on it after | 0.07 s / 0.18 s | 0.10 s / 0.17 s | 0.08 s / 0.12 s |
| Overshoot past the middle | 0.0 cm / 2.8 cm | 0.0 cm / 3.9 cm | 0.0 cm / 0.0 cm |
| On the head while locked | 96 % / 67 % | 94 % / 55 % | 95 % / 91 % |
| On the head while pressed | 96 % / 67 % | 93 % / 45 % | 95 % / 91 % |
| Off the middle once settled | 3.8 cm / 9.4 cm | 2.3 cm / 8.8 cm | 2.5 cm / 6.4 cm |
| Never got there | 2 of 31 | 0 of 58 | 0 of 12 |
| Stopped by itself | 3 of 31 | 4 of 61 | 0 of 12 |
| Threw its gain away | 0 of 31 | 1 of 61 | 0 of 12 |

| No gain yet | Clip `00-08-21` | Clip `00-11-16` | Clip `00-19-13` |
|---|---|---|---|
| First on the head after | 0.49 s / 0.69 s | 0.52 s / 0.72 s | 0.50 s / 0.73 s |
| Stays on it after | 0.49 s / 0.69 s | 0.55 s / never | 0.50 s / 0.74 s |
| Overshoot past the middle | 0.0 cm / 3.4 cm | 0.0 cm / 1.3 cm | 0.0 cm / 0.0 cm |
| On the head while locked | 87 % / 83 % | 85 % / 61 % | 84 % / 81 % |
| On the head while pressed | 71 % / 59 % | 63 % / 8 % | 70 % / 57 % |
| Off the middle once settled | 3.6 cm / 6.4 cm | 2.3 cm / 9.2 cm | 2.6 cm / 7.1 cm |
| Never got there | 1 of 31 | 2 of 58 | 0 of 12 |
| Stopped by itself | 1 of 31 | 3 of 61 | 0 of 12 |
| Threw its gain away | 0 of 31 | 0 of 61 | 0 of 12 |

| Target killed | Clip `00-08-21` | Clip `00-11-16` | Clip `00-19-13` |
|---|---|---|---|
| Next head after a kill | 0.22 s / 0.26 s | 0.23 s / 0.39 s | 0.23 s / 0.31 s |
| Stopped by itself | 0 of 30 | 0 of 54 | 0 of 12 |
| Threw its gain away | 0 of 30 | 0 of 54 | 0 of 12 |

**47 moves fast in 32 of these presses,** because he walks the recorded path. That is where the bad tenth comes from:

| Gain known | Presses | On the head while locked | Bad tenth | Off once settled | Stopped | Never got there |
|---|---|---|---|---|---|---|
| 47 stands or walks, under 2 m/s | 72 | 95 % | 91 % | 2.0 cm | 2 | 0 |
| 2 to 4 m/s | 24 | 91 % | 33 % | 6.1 cm | 4 | 2 |
| Over 4 m/s, running | 8 | 82 % | 31 % | 7.8 cm | 1 | 0 |

In both of your own presses you stood still. So the first row is probably closest to how you play.

## What the scores show

Reported, not fixed:

- **6 presses with a known gain, and 3 without one, end with "total turn over 2x FOV + 20 deg".** The mod gives up when the camera has turned 50 degrees since the lock, and the lock is gone for the
  rest of the press. In the 6 the camera passes a target 2 to 8 m from 47, mostly while 47 moves faster than 2 m/s. Clip `00-08-21`: frames 3730, 5716, 9961. Clip `00-11-16`: 3838, 5566, 17521.
- **One of your own presses (clip `00-11-16`, frame 19640) stops and loses its stored gain,** "render FOV differs from the cached gain's". Your ini has the gain for zoom 25, and the press zooms from 40 to 30.
  With no gain at all the same press works.
- **When 47 moves past somebody quickly, the aim trails behind the head,** often 10 cm and more, so it is near the edge of the head or off it.
- **It matters a lot whether the game shows the mouse 1 or 2 frames later.** A copy that turned 3 times as hard was on the head 0.04 s sooner in most presses with 1 frame. With 2 frames it shook and
  stopped by itself in 101 of 104. The command called it mixed and worse. Don't make the aim stronger before that question is settled.

## What the scores can't tell

- **Whether a shot hits.** No shot is fired, the head's shape isn't known, and walls and other people in the way aren't looked at.
- **Recoil.** It isn't modelled, so the aim during a burst is not scored.
- **How it feels.** A jerky aim and a smooth one with the same times score the same, apart from the overshoot.
- **What NPCs would do.** They walk where they walked. 47 walks the recorded path too.
- **Other settings.** Both builds get the mod's defaults (strength 0.4, 15 degrees, lead 1) plus the sensitivity value from your ini. The menu's other settings aren't tried.
- **Other places.** Three recordings, and 102 of the 104 presses are scripted. They start wherever the view was, not where you would have pressed, and
  in 32 of them 47 moves faster than 2 m/s.
- **A small change in every press.** A build that is 0.02 s slower in all 104 presses gives "the same", and that is a fifth of 0.09 s. The two columns with the typical press show it, so look at them too.
- **A change in few presses.** 6 of 104 presses that get better are counted in the table but give "the same".

A verdict says which build aims better in this lab. It doesn't replace the in-game test.

## Decisions taken

- Checked first: the DLL in the game folder is the one from entry 49, and that is `311ac38b`, so `benchmark.py` was right. Only the date in its comment was a day off.
- Commits before 2026-12-21 can't be scored, and I didn't stop to ask about it. The installed build and the ones back to `bd5dd72` build as they are. The older ones fail in the lab's own code (`replay.cpp` and the stand-in
  need parts the mod didn't have yet), so no change to the mod or the recorder would be needed.
- Scripted presses start with the right gain for their zoom. With the gain from your ini (made at another zoom) most would only show the "render FOV differs" stop.
- The replay got options to play one press, stage a death, show the mouse 2 frames later and make the aim worse on purpose. Its old modes give the same bytes as before.
- The first try at a planted overshoot, 3 times the turn, mostly wasn't one: the mod takes into account what is still on its way. The one used now forgets that.
- A press that never reaches the head gets no overshoot score. It used to count as "less overshoot".
- 7 replays run at once, of 12 threads.

## Self-check

| What | How | Result |
|---|---|---|
| The same build scores the same | Default comparison: two separate builds, 104 presses, three situations, 1 and 2 frames | every score identical, "the same" |
| Slow (a third of every turn) | Copy of the mod, all recordings | worse. Stays on it after 0.24 s, was 0.09. 95 presses worse, 1 better |
| Overshooting (twice the turn, forgets what is on its way) | same | worse. Typical overshoot 51 cm, was 0. Stops by itself in 44 presses, was 7 |
| 20 cm low | same | worse. 20.8 cm off once settled, was 2.8. Never on the head in 94 of 101 |
| Numbers by hand | Four presses read frame by frame: camera, head, distance, angle | match |
| Numbers by other code | All 101 presses with a known gain, with a separate reader and the camera the mod itself read. Next head too | equal. Overshoot up to 3 mm apart, two ways to say "direction" |
| Who is within reach | The rule against whom the mod really locked first | 101 of 104. The other 3 are ties within 0.05 degrees |
| Old replay modes | 7 combinations, old and new program | the same bytes |
| Older commits | Built and played | `bd5dd72` and five later ones work. `553ab71` and `97882c0`, both older, don't build, and the command says so |
| `run.bat` | Whole, twice. After that only the scores' text and gaps changed: the three `scores-` suites again | 50 of 50 both times. 2 min 13 s, it was 2 min 6 s with 47. 3 of 3 |
| `test_lab.py` | 78 tests, 31 of them new | all pass |
| `coverage.bat` | Whole | works, 136 s |
| `planted.py` | 2 of its bugs, not the whole list | both caught |

**Not tested:** a real change to the aim that is better in the game too, there is none yet. Presses while the zoom changes, apart from your own two. The benchmark warned "slower"
for skeletons in the first of the two runs and not in the second. The mod is the same in both.

**Files:** new in `tools/lab`: `scores.bat`, `scores.py`, `score_compare.py`, `aim_presses.py`, `aim_score.py`, `planted_scores.py`, `test_scores.py`. Changed: `replay.cpp`, `replay.py`, `recording.py` (reads frames
without their NPCs, faster), `suites.py`, `test_lab.py`, `benchmark.py` (a comment), `docs/specs/test-lab-roadmap.md`. Nothing under `Mods/`, `sdk/` or in the SDK clone.

## Entry for PROJECT.md

> 74. 2026-12-28: aim scores built (stage 6 done, `docs/reviews/lab-scores-impl.md`). `tools\lab\scores.bat` plays 104 presses from the three recordings in two builds and says better, worse, the same
> or mixed. Default: the worktree against the installed build, today "the same", every score identical. Baseline: on the head after 0.09 s, on it 94% of the time, next head after a kill 0.23 s, first press of
> a session 0.51 s. 47 moves faster than 2 m/s in 32 presses, and the bad ones are mostly there. Agent 1 reports `run.bat` 50 of 50, no mod change. The head size (10 cm around the middle) is an assumption, and no shot is fired. Found, not fixed: 6 of 104 presses end with "total turn over 2x FOV + 20 deg", and
> the stored gain is thrown away when pressing at another zoom. Open: whether the game shows the mouse 1 or 2 frames later. A stronger aim is partly better with 1 and useless with 2.
