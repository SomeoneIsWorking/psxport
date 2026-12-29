---
id: 0326
title: Some tools still press the game's buttons
status: open
symptom: trailer and test tools steer a title with simulated presses
state_items: []
tags: [tools]
created: 2026-12-30
updated: 2026-12-30
---

# 0326: Tools that press buttons

The user's rule of 2026-12-29: no test, check or tool simulates a press, touch or pointer move. A tool uses a control-channel command that calls
the game's own function (`warp`, `newgame`, `menu row`).

To go, with their documentation:

- `tools/port/film.py`, `tools/port/game_music.py`, `tools/port/update_check.py` and `tools/psx_pad.py`: their press parts.
- Every title's `tools/trailer.py`: its takes move the player by presses. New takes need the title's own demos, replays of its own
  attract mode or commands before the next trailers are filmed.
- psx-toy-story-2 `tools/route.py`, `tools/headless_run.py`; psx-tomba `tools/title_prompts.py`, `tools/oracle_title.py`; psx-mega-man-x4
  `tools/behavior.py`.
- The control channel's `press`, `release`, `tap` and `key` verbs, once nothing uses them.
