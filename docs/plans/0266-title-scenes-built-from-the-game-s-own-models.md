---
id: 0266
title: Title scenes built from the game's own models
status: in-progress
created: 2026-12-23
---

# 0266 — Title scenes built from the game's own models

The user (2026-12-23): if showing a game's title screen at once is so hard, the selector can have scenes of its own that
look like them, made from the game's models and textures, without running the games.

Today (0253) each panel is the game itself, run to its title screen behind the picture it left the last time. The first
time takes 1.7 s for Spyro and 7 s for Crash on the Ally, and each panel is a whole second machine.

## Design

- A title gives the selector a scene: which models, animations and textures to read from the player's disc, where they
  stand, the camera and the backdrop. The selector draws it itself, from its first frame, the first time included.
- Nothing from the game is shipped: the scene is a list of places on the disc and positions, and the reading happens on the
  player's PC, in the background if it takes more than a frame or two.
- One reader for each model format: Spyro (three games), Crash (three games). Tomba and Spider-Man keep their paintings.
- It replaces 0253's panel sessions where a title has one; when all do, `PanelRun`, the panel's memory card and the kept
  pictures go.

## Order

1. Spyro 1: Spyro's model and one idle animation under the logo.
2. Spyro 2 and 3, then the three Crash titles, each beside a picture of the real title screen.

## Open

- Reading time of the needed parts from a compressed disc image is not measured.
