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

## Progress

| title | trailer |
|---|---|
| Spyro 1/2/3 | public since 2026-12-25: <https://youtu.be/yGBKGBcznjI>, Short <https://youtube.com/shorts/HpQoVFXLNpM>; opens the README |
| Tomba! 1/2 | not started |
| the other nine | not started |
