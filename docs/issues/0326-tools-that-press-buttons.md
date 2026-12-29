---
id: 0326
title: Some tools still press the game's buttons
status: resolved
symptom: trailer and test tools steer a title with simulated presses
state_items: []
tags: [tools]
created: 2026-12-30
updated: 2026-12-30
---

# 0326: Tools that press buttons

The user's rule of 2026-12-29: no test, check or tool simulates a press, touch or pointer move. A tool uses a control-channel command that calls
the game's own function (`warp`, `newgame`, `menu row`).

Fixed on 2026-12-30. The control channel's `press`, `release`, `hold`, `tap`, `key`, `text`, `mouse`, `gamepad` and `touch` verbs, the owner
behind them (`input/input_injection.*`, `Pad::injectButtons`) and the `PSXPORT_FORCE_*` knobs are gone, so no tool can press anything.
`menu choose <row>` does what choosing a menu row does; `update_check.py` uses it.

Removed with them: `tools/psx_pad.py`, `tools/port/game_music.py`, the comparison drivers `tools/oracle/{compare,compare_cores,picture}.py`,
every title's `tools/trailer.py`, psx-toy-story-2 `tools/{route,headless_run,execution_ledger}.py`, psx-crash `tests/pose_model_switch.py`
and psx-crash-bash's `pause` debug command. psx-mega-man-x4 `tools/behavior.py` never pressed anything and stays.

A recording of a player's own play (`PSXPORT_PAD_REPLAY`, bug reports) still replays: those are the player's presses.
