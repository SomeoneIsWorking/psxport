---
id: 0307
title: Moving a button on the Controls page left another action without one, and a PlayStation pad's prompts kept the old picture
status: resolved
symptom: custom controller settings do not work right; after a change another move has no button, and the prompts still show the original one
state_items:
tags: input, controller, prompts, tekken3
created: 2026-12-26
updated: 2026-12-26
---

# 0307: Moving a button left another action without one, and the prompts kept the old picture

Reported for Tekken 3 v0.4.0 with a DualSense; the player reset the buttons and gave no detail.

- **Cause, action:** `KeyMap::take` took the pressed button from the action that had it. That action was left with none and the
  button the row had before did nothing.
- **Cause, prompts:** the game's own picture of a button was kept for every PlayStation pad, even where the player or the title's
  layout had moved the action to another button.
- **Fix:** an action that loses its only button or key gets the row's old ones. `GlyphSet::ownPicture` keeps the game's picture
  only where that button is the one that does the action.
- A moved button also took the grey of the game's own picture, a colour for each row, and hardly showed: a font's `buttonInk` now
  colours every button it draws, and Tekken 3's command list names its white.
- **Seen:** Tekken 3 with a simulated PlayStation pad, Left Punch on R1: Both Punches took Square, both did their move in Freestyle, and
  the command list names R1 and Triangle, or RB and Y on an Xbox pad.
