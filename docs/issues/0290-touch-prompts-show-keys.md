---
id: 0290
title: On a touch screen the games' prompts show a keyboard key
status: resolved
symptom: played by touch, a prompt drawn by the game shows the last keyboard or controller button, such as Enter
state_items:
tags: input, touch, ui
created: 2026-12-24
updated: 2026-12-26
---

# 0290: On a touch screen the games' prompts show a keyboard key

- **Cause:** `GlyphSet` had no touch family, so a finger left the last key or button in the prompts.
- **Fix:** a finger on the touch buttons selects `PadFamily::Touch`. A prompt's glyph is then a round cap with the picture of the touch
  button that presses it, one on screen before one put away (`GlyphSet::touchPlace`, `TouchIcon`). A button no touch control presses keeps
  its PlayStation picture. Names in texts come from `GlyphSet::controlName`. The menu's line of prompts is hidden: its rows are tapped.
- **Tekken 3** keeps its own pictures by touch: both punches share one icon and both kicks another, while the places in a cluster are the
  touch buttons'.

## Pictures still missing

Another picture stands in for gas and brake, left and right of punch and kick, a throw, a race item, talk, all four directions in one, and
the mouse buttons. LT and RT are grey on black and hard to read on dark pictures.
