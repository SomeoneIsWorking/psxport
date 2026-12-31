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
- No music, neither the game's nor any other (user, 2026-12-29); the game's sound effects stay. No films, and no voices where they can be left out.
- It is looked at as a viewer sees it before it goes up. Uploaded unlisted, public only when YouTube's copyright check is clean. A refused
  game is left out: a strike would hit the whole channel.
- Then it opens the game's README.

Asked for again on 2026-12-31. Started that day: all PS1 trailers new, without music, each showing everything its README lists. Spyro first, for the
style; then Crash, Spider-Man, Vagrant Story, Crash Bash, CTR, Mega Man X4, Tekken 3 and C-12. Toy Story 2 waits for its aiming mode (its plan 0079),
Tomba! for its next release.

## How it is filmed

`film <path>` on the control channel writes every picture the player would see, menus and touch buttons included, as raw frames into one
file or pipe, and `wav <path>` its sound. A pipe holds the game back until the encoder has taken the picture, so no picture is lost at any
load, and input sent at a film frame lands on it. `tools/port/film.py` drives a build that way and makes takes for re-harness
`tools/trailer_cut.py`.

`tools/port/trailer_card.py` makes the end card. Trailers have no music (user, 2026-12-29); `tools/port/game_music.py`, which recorded a level's music, stays but no
trailer uses it. A title's own part is `tools/trailer.py` (the takes),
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
| Spyro 1/2/3 | public since 2026-12-25, with Spyro 2's Glimmer music: <https://youtu.be/ghgdL45asRQ>, Short <https://youtube.com/shorts/JevXuu9wmIE>; opens the README. The first version (yGBKGBcznjI, HpQoVFXLNpM) is to be taken down |
| Tomba! 1/2 | public since 2026-12-25: <https://youtu.be/x-gCv1AwQ_s>, Short <https://youtube.com/shorts/3urJzx71yWg>; opens the README |
| Mega Man X4 | public since 2026-12-25: <https://youtu.be/hSonNfb81h4>, Short <https://youtube.com/shorts/mPT3Xm1bg0g>; opens the README |
| Spider-Man | public since 2026-12-25, with the first game's title music: <https://youtu.be/w2QuTQ0jjNc>, Short <https://youtube.com/shorts/rc1XVq_mp2o>; opens the README |
| Crash | public since 2026-12-25: <https://youtu.be/LqkRXKrxLqY>, Short <https://youtube.com/shorts/DKMPpuLJAVc>; opens the README |
| CTR, Crash Bash, Toy Story 2, C-12, Vagrant Story | takes filmed and looked at (plans 0061, 0060, 0092, 0011, 0073 of their repos); not cut |
| Tekken 3 | after those |

A title that is interpolated is measured before it is filmed: the main figure's place in every picture of a take with a moving camera (`tools/port/film_motion.py`). An
in-between that lands on its later neighbour passes every contact sheet (psx-spider-man 0069, seen by the user in the public trailer).

## Where it stands, 2026-12-25 (the PC restarts)

- No upload was under way. Nothing is a half-made draft: the drafts of the public videos are gone.
- Paused 2026-12-25 for defects (user). Tomba!, Mega Man X4 and Crash still carry a made-up tune: film them again with their `tools/trailer.py`, cut them to the game's music,
  and swap the links. The working scripts (cut specs, upload, check and publish) are in `scratch/trailer-scripts/` of the workspace's psxport checkout.
- Order: the others with their releases.
- Tekken 3 with a second controller (0255): the fight of two starts; that controller 2 moves the second fighter is not shown yet.
- The takes are in `scratch/film/takes/` of each repo; the plans there list the useful pictures.

A collection's trailer claims 60 fps only when every 30 fps game in it is interpolated.
- `film` writes one picture a present. A take of a 30 fps setting is filmed at `rate` 30; a 60 fps take whose title held an in-between back
  runs too fast there, so count the pictures of a take against the game's fields before using it.
