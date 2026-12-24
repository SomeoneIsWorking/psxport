---
id: 0283
title: The games' own menu entries can be clicked and tapped
status: planned
created: 2026-12-24
---

# 0283: Menu entries that can be clicked

An expectation of the user's, 2026-12-24: players will ask for it, and the work is dreaded. An idea beside plans 0281 and 0282, not scheduled;
C-12's controls come first.

A small way, suggested by the coordinator:

1. One piece in psxport takes a list from the game: each entry's rectangle on the game's screen, and which is selected. It does the hit
   test for mouse and touch, with the widescreen and scaling maths in one place.
2. A game supplies only the list, from its own menu state and the positions of the text it draws. Pointing at an entry moves the
   game's own cursor there, a click presses its confirm button. No menu is redrawn.
3. Until a game has a list, in menus only: the wheel moves the cursor, left click confirms, right click goes back. That needs one fact per
   game: whether a menu is open.

First games: those whose menus plan 0281 opens up anyway. What one menu's list costs is written down there, for an estimate from work
done rather than a guess.
