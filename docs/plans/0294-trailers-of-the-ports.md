---
id: 0294
title: A trailer of what each port adds, one for each of the eleven PS1 releases
status: in-progress
created: 2026-12-25
---

# 0294: Trailers

Asked for on 2026-12-25 for all eleven PS1 releases, after the ones of X-Men Legends II, Little Fighter 2 and Benefactor. Spyro and Tomba! first.
Player reports and defects go before it.

- A trailer shows what the port adds, not the game: widescreen against 4:3, 60 fps where the game ran at 30, sharp 3D, controls for keyboard
  and mouse, controller and touch, the Options menu in the game's look, quick save, speed-up, the right-stick camera, and what is the title's own
  (co-op in Mega Man X4; water, fire and shadows in Tomba! 2; vegetation in Spyro).
- 30 to 60 seconds in landscape, and a Short from the same takes. Short captions, without "we". Only what the released version has.
- No game music under the trailer's own; no films and no voices of the game where they can be left out.
- It is looked at as a viewer sees it before it goes up. Uploaded unlisted, public only when YouTube's copyright check is clean. A refused
  game is left out: a strike would hit the whole channel.
- Then it opens the game's README.

## How it is filmed

`film <path>` on the control channel writes every picture the player would see, menus and touch buttons included, as raw frames into one
file or pipe, and `wav <path>` its sound. A pipe holds the game back until the encoder has taken the picture, so no picture is lost at any
load, and input sent at a film frame lands on it. `tools/port/film.py` drives a build that way and makes takes for re-harness
`tools/trailer_cut.py`.

`tools/port/trailer_card.py` makes the end card and `tools/port/trailer_music.py` the tune. A title's own part is `tools/trailer.py` (the takes),
`tools/trailer_shots.json` (the cut) and `tools/trailer_card.json`, run from the title's root; the first is Spyro's.
In a wipe, the shot is the original and `wipe` the port: the line uncovers `wipe` from the left.

What the first two taught:

- Film the released version's features only. A take pair (4:3 and 16:9, 30 and 60 fps, original and high resolution, a setting off and on)
  starts from one saved moment and gets the same input, so the wipe or the two panels line up picture for picture.
- 1920x1080, the game's music off and its effects on. A take is 4 to 6 seconds of something happening, not a character that stands still;
  one with a wipe shows the difference in every second. Two or three quiet scenes of at least 400 pictures are for the end card.
- Takes: widescreen (two places), 60 fps where the game ran at 30, sharp 3D (something near, with edges), the title's own additions, the
  Options menu and the Controls page with a key being changed, touch, quick save with something going wrong before the load, speed-up.
- No menu or touch take may show a defect. One found is an issue of the title, and the take is made after its fix or without the spot.
- Look at contact sheets of every take. Film on the Ally through `ally.py`, pull the takes to `scratch/film/takes/`, put `.scratch-keep`
  in `scratch/film/`, and delete every trial and the Ally's tree.

## Progress

| title | trailer |
|---|---|
| Spyro 1/2/3 | public since 2026-12-25: <https://youtu.be/yGBKGBcznjI>, Short <https://youtube.com/shorts/HpQoVFXLNpM>; opens the README |
| Tomba! 1/2 | public since 2026-12-25: <https://youtu.be/x-gCv1AwQ_s>, Short <https://youtube.com/shorts/3urJzx71yWg>; opens the README |
| Mega Man X4 | public since 2026-12-25: <https://youtu.be/hSonNfb81h4>, Short <https://youtube.com/shorts/mPT3Xm1bg0g>; opens the README |
| Spider-Man | on hold (user, 2026-12-25): the published one was deleted, and none is made until Enter Electro is interpolated (psx-spider-man 0070) |
| Crash | both versions cut and looked at, thumbnail made; uploaded once Warped's race shows 60 pictures a second (psx-crash issue 0072), with that release |
| CTR, Crash Bash | takes filmed and looked at (psx-crash-team-racing plan 0061, psx-crash-bash plan 0060); not cut |
| Tekken 3, Toy Story 2, C-12 | after those |
| Vagrant Story | not started |

A title that is interpolated is measured before it is filmed: the main figure's place in every picture of a take with a moving camera (`tools/port/film_motion.py`). An
in-between that lands on its later neighbour passes every contact sheet (psx-spider-man 0069, seen by the user in the public trailer).

## Where it stands, 2026-12-25 (the PC restarts)

- No upload was under way. Nothing is a half-made draft: the drafts of the public videos are gone.
- Every title has its tune (`trailer_music.py`). The working scripts (cut specs, upload, check and publish) are in `scratch/trailer-scripts/` of the workspace's psxport checkout.
- Order: Crash cut and uploaded; the others as their takes come. Spider-Man after its plan 0070.
- Crash 3's motorbike race shows 30 pictures a second (issue in psx-crash), so it is not in the trailer.
- Tekken 3 with a second controller (0255): the fight of two starts; that controller 2 moves the second fighter is not shown yet.
- Toy Story 2 and C-12: `tools/trailer.py` is in each repo, no take filmed; the next step is in their plans (psx-toy-story-2 0092, psx-c12 0011).
- Vagrant Story: no script and no take; the takes to film are listed in psx-vagrant-story plan 0073.
- CTR and Crash Bash: every take is in `scratch/film/takes/` of its repo; the plans there list the useful pictures.
- Crash 3's race: an unbuilt fix is in psx-crash `scratch/race60/` (its issue 0072).

A collection's trailer claims 60 fps only when every 30 fps game in it is interpolated.
- `film` writes one picture a present. A take of a 30 fps setting is filmed at `rate` 30; a 60 fps take whose title held an in-between back
  runs too fast there, so count the pictures of a take against the game's fields before using it.
