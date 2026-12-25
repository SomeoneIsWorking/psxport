---
id: 0300
title: A PC port from the first start, with nothing to set up
status: in-progress
created: 2026-12-25
---

# 0300 — A PC port from the first start

Asked for on 2026-12-25: with no option touched, every game should already be a nice experience and look like a PC port, not like a
poorly made PlayStation emulator.

## What a new player got

| | default in the player's window until 2026-12-25 |
|---|---|
| aspect | the screen's (Auto) |
| 60 fps | on where the title interpolates |
| resolution | **the PlayStation's own, 240 lines** |
| perspective textures | off: floors and walls bend near the camera |
| steady vertices | off: edges step as the camera turns |

Agent runs and trailers set the resolution themselves, so no check ever showed the first row a player sees.

## Steps

1. Resolution Auto, the window's own, in the player's window (`Mods::init`). Done 2026-12-25; reaches each title with its next release.
2. Perspective textures and steady vertices on by default, title by title: the same saved moments with both off and on, in at
   least three places with near floors, walls, water and a turning camera. A title where either breaks something keeps it off until
   the cause is fixed (psx-c12 0016 is one known case).
3. A new player's first five minutes in every game: an empty home folder, no setting touched, the player's window at 1920x1080. Listed
   per title: logos and legal screens, black sides, blurred or blocky 2D and text, PlayStation words and button names, waits, menus
   that look like another program's, controls that need explaining. Each finding is an issue or plan of its title.
4. The release check starts from the empty home folder too (`play.sh` does), and its pictures are judged against this list.

## Findings

Every title (2026-12-25, an empty settings file on a 1280x800 screen, Tekken 3 and Crash Bash): the game opens borderless full screen
and fills a Steam Deck's 16:10 screen, menus included; the films stay 4:3 with black sides, as they were drawn.

- Tekken 3 and Crash Bash keep a thin black strip above and below the picture: the lines the original left unused behind a television's edge.
  The picture should fill the screen's height.
- Crash Bash's rules pages show the PlayStation's circle, square, cross and triangle although no controller is connected; Toy Story 2 shows the
  player's own buttons. Every title's button pictures are to follow the device in hand.
