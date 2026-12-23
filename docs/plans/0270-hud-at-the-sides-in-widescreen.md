---
id: 0270
title: HUD at the sides of the widescreen picture in every game
status: in-progress
created: 2026-12-23
---

# HUD at the sides of the widescreen picture in every game

The user asked (2026-12-23) that in widescreen, a HUD element which stood at the left or right side in 4:3 stands at that
side of the wide picture, in every game. An element across the centre stays at the centre. Nothing is stretched, 4:3 is
unchanged, and menus keep their own layout.

An element moves as one piece, by the margin on its side, at the place the title draws it: `anchorHudElement`
(`runtime/psx/present/hud_anchor_packets.h`) for one the guest draws. The distance to the edge is the one it had in 4:3.
An element that slides in from off screen starts beyond the wide picture's edge.

| Title | State |
|---|---|
| Crash Bash, CTR (races), Tomba! 1, Tomba! 2, Spider-Man 1/2, Mega Man X4 | has it (each title's HUD anchor); CTR's adventure hub counters remain (its issue 0049) |
| Toy Story 2 | missing: lives, battery, coins and weapon gauge stand at their 4:3 places (seen 2026-12-23) |
| Crash 1/2/3 | no owner found: fruit, crates and lives |
| Spyro 1/2/3 | no owner found in the code: check the gem, dragon and life counters |
| Tekken 3 | no owner found: the health bars run from the centre outwards, so decide with a picture |
| C-12, Vagrant Story | no owner found: check their gauges |

Next step for each remaining title is a 16:9 picture in play, then its anchor and a new README picture.
