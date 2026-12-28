# Scene pictures: implementation notes

Task: `docs/handoff-prompts/agent-1-lab-pictures.md`. Stage 7 of `docs/specs/test-lab-roadmap.md`.

## Summary

- **The lab now draws what the mod puts on the screen.** `tools\lab\pictures.bat` makes one page with eleven made-up scenes: boxes, skeletons, tracers, dead NPCs, NPCs
  out of range, a crowd and five more. With `--recordings` it adds twelve pictures from your own recordings.
- **If you see something wrong in a picture, say so.** Every picture has a line that says what it should show.
- **`run.bat` draws the eleven scenes again every time** and fails when one changes. It names the picture and puts old, new and difference side by side.
- **A new picture is only saved when you run `pictures.bat --accept`.**
- **A picture is not a screenshot.** There are no walls, no game image and no menu in it. Grey is drawn by the lab: the floor, and where each person really is.
- **The mod wasn't changed,** nothing was installed.

## How to run it

| Command | What it does |
|---|---|
| `tools\lab\pictures.bat` | The eleven scenes against the saved pictures, and the page. Half a minute, a second time 5 s |
| `tools\lab\pictures.bat --recordings` | Also four pictures from each recording |
| `tools\lab\pictures.bat --clip <clip.hmrec> --frames 2600 3400` | These frames of one recording |
| `tools\lab\pictures.bat --accept` | The new pictures are right: save them all |
| `tools\lab\pictures.bat --accept tracers dead` | Only these |

- The page: `tools\lab\out\pictures\pictures.html`. It is one file with the pictures inside, so it can be sent to a phone. Tap a picture for its full size.
- The saved pictures: `tools/lab/pictures/*.png`, 11 files, 331 KB, in the repo.
- After a failed `run.bat` the page and `<scene>-old-new-difference.png` are in `tools\lab\out\run\pictures`. Orange is gone, blue is new, pink is in another colour, dark grey is as before.

## The scenes

| Scene | What it is for |
|---|---|
| `boxes` | Boxes from 4 to 35 m, one NPC at the screen edge without a box |
| `skeletons` | Standing, walking, aiming, sitting |
| `own-colours` | Other colours, opacity, thickness 4 |
| `tracers` | Two in view, one to each side, two behind the camera |
| `looking-up` | The camera looks up, two people are behind it. Their lines must stay in the lower half |
| `dead` | One alive, one dead on the floor, one dead and still standing |
| `out-of-range` | 36 m: everything. 50 m: no skeleton. 70 m: nothing |
| `crowd` | 60 people |
| `from-above` | A camera that looks down |
| `close-up` | Lines cut by the screen edge |
| `aimbot-mark` | The light blue x on the aimbot's target |

## What a picture can't show

- **Walls and the game itself.** The mod draws its lines over everything, so in the game they are on top of the scene too, but you can't see here what they cover.
- **The menu.** It has its own preview, `tools/menu-preview`.
- **The exact letters.** The mod's 2D text went unnoticed in the lab before, now it is caught. In a normal game that is only the x on the aimbot's target. It is drawn as two strokes
  in the right place and colour, but its size is my guess. The names of the probe window would be small boxes instead of letters, no scene has them.
- **47.** The mod draws nothing on 47.
- **Real people's shapes in the made-up scenes.** The poses are typed in by hand. The recordings have the real ones.
- **In recordings, NPCs without recorded bones** are a grey post. Which NPCs those are was decided when recording (too far away, or bones that couldn't be read).
- **The graphics card's own choice of pixels.** A line can be one pixel off from the game's at a steep angle.
- **Anything about time:** flicker, or lines that lag behind.

If the mod starts to use a drawing function the lab doesn't know, the pictures fail and say so, instead of leaving it out.

## How it compares, and why these limits

Every PNG also holds the list of its lines: both ends in pixels, and the colours. **The lists are compared, not the pixels.** Each line looks for its nearest partner, and each partner is used once.
So the order doesn't matter, nor from which end a line is drawn, and a line that is missing under another one is noticed. The pixels are made from the list. The suite checks that a saved picture shows its
own list, so nobody can edit one without the other.

| | Limit | Why |
|---|---|---|
| Each end of a line | 0.45 pixels | The ends are stored to a hundredth of a pixel. An unoptimised build of the mod gives the same files to the last byte, so this is room for a harmless rewrite of the maths, not something needed today. The copies that make up a thick skeleton line are 1 pixel apart: from half a pixel on, one could pass for its neighbour |
| Red, green, blue, opacity | 2 of 255 | Rounding can make 1. Nobody sees 2 |

The grey lines are compared too, but on their own: if only they changed, the message says that it isn't the mod.

## Planted bugs

Each put into a copy of the mod by `planted.py`. The five from the task first:

| Bug | Pictures that change | Caught by other suites too |
|---|---|---|
| Boxes 1.08 m high (`box-height`) | 10 of 11 | yes |
| A skeleton line from the wrong arm (`skeleton-crossed`) | 8 of 11, the ones with skeletons | yes |
| Tracers to the wrong side (`tracer-mirrored`, new) | `tracers`, `looking-up`, `crowd`, `close-up` | yes |
| Dead NPCs still drawn (`dead-collected`) | `dead` | yes |
| Red and green swapped (`box-color`, new) | 11 of 11 | **no** |
| Boxes 2 pixels too wide on each side at 4 m (`box-wide`, new) | 10 of 11 | **no** |
| Boxes without a left side (`box-open`, new) | 10 of 11, the ones with boxes | yes |
| Tracers to people behind go to the top when you look up (`tracer-behind`) | `looking-up`, added because no other scene showed it | yes |

Without a bug all pass. So the pictures catch a wrong colour and a small shift, which nothing in the lab noticed before.

## Decisions

- **The list is inside the PNG,** not in a file next to it. One file to look at, compare and accept.
- **No new program.** The scenes are in the lab's scenario program, the recordings go through the replay program. So the coverage report and the planted bugs cover them without changes.
- **The NPCs in these scenes have their own poses,** set through the same bones the mod reads. The older test's figure leans and has straight arms: fine for numbers, but it doesn't look like a person.
- **Recordings are drawn at 2560 x 1080,** because their camera has that shape. The made-up scenes are 1920 x 1080.
- **From each recording: the fullest frame of each quarter,** so that there is something to see.
- **Tracers are on in the recording pictures,** whatever was set when recording.

## Self-check

**Checked:**

- **I looked at all eleven pictures and the twelve from the recordings.** Boxes stand on the people, from the feet to just over the head. Skeletons look like people, in the recordings too.
  Tracers go to the feet or to the edge on their side. I also looked at old, new and difference for three planted bugs.
- **The same code twice gives the same pictures,** byte for byte. The suite checks it in every run.
- **`run.bat`: all 51 pass,** the 50 from before and `pictures` (9 s). `coverage.bat`: every suite measured. `test_lab.py`: 120 tests, 42 of them new. `scores.bat --base bd5dd72` still builds that old commit.
- **All 8 planted bugs were caught,** see above.
- **A drawing function the lab doesn't know** makes the pictures fail with a message. Tried once in a copy with a triangle, not part of `planted.py`.
- **The speed:** the first full run marked `+ tracers` as slower (16.9 to 19.9 microseconds). `AimAssist.cpp` is the same as in the installed build, and a second measurement gave 17.2 and 17.0. It was noise.
- **The page** at 390 pixels wide in a browser on the PC.

**Untested:**

- **Against the real game.** Nobody has laid a picture next to a screenshot of the same moment.
- The page on a real phone.

**Files:** new in `tools/lab`: `pictures.bat`, `pictures.py`, `picture.py`, `picture_compare.py`, `picture_frames.py`, `picture_page.py`, `picture_scenes.h`, `shot.h`, `test_pictures.py`, `pictures/` (11 PNGs).
Changed: `scenarios.cpp`, `replay.cpp`, `suites.py`, `planted.py`, `test_lab.py`, `tools/perf/stand_in_sdk.cpp` (the screen width can differ), the roadmap. Nothing under `Mods/`, `sdk/` or in the SDK clone.

## For `PROJECT.md`

> 76. 2026-12-28: scene pictures built (stage 7 done, `docs/reviews/lab-pictures-impl.md`). `tools\lab\pictures.bat` draws eleven made-up scenes as the screen would show them, `--recordings` adds twelve from the
> recordings, all on one page: `tools\lab\out\pictures\pictures.html`. `run.bat` (now 51 suites) compares the eleven with `tools/lab/pictures` line by line, to 0.45 pixels, and fails with old, new and difference side by side.
> `pictures.bat --accept` saves new ones after an intended change. New planted bugs: a wrong colour and boxes 2 pixels too wide are caught by the pictures alone. No walls, game image or menu in a picture, and none has been compared
> with a real screenshot yet.
