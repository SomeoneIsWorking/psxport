---
id: 0301
title: Near surfaces cover far ones in every 3D game
status: planned
created: 2026-12-25
---

# 0301: True depth in the games that have none

A player's report on Toy Story 2 (its GitHub issue 3) and the user's remark that such faults belong to the framework, both of 2026-12-25.
The original sorts a polygon by one depth, so a long one covers what stands in front of it: a wall over a door frame, a cupboard over a chair.
psxport tests depth per pixel for the draws a title marks (`present::DepthTest`, docs/presentation.md, Depth); without a mark a
game keeps the original's faults and its menu shows no such setting.

| title | marked |
|---|---|
| Spyro 1/2/3, Tomba! 1/2, C-12, Spider-Man 1/2 | yes |
| Toy Story 2 | since 2026-12-25 (psx-toy-story-2 0096), scenery and characters in all 15 levels |
| CTR | not needed: marking the whole track changed at most 137 of 518,400 pixels in 12 places on four tracks (2026-12-25); karts and objects share their drawer with the HUD models and show no such fault |
| Tekken 3 | not needed: fighters are sorted polygon by polygon in fine steps with the stage behind them; depth on the fighters changed nothing visible in King's and Heihachi's throws (2026-12-25) |
| Crash Bash | since 2026-12-25, every world model in all levels |
| Crash 1/2/3 | no |
| Vagrant Story | not needed: with rooms and characters marked, the same frames in 20 rooms differed in at most 1,354 of 921,600 pixels (2026-12-26) |
| Mega Man X4 | not needed: its levels are 2D |

Each title: draw the same saved frames in the original order and with depth, over many camera places, and mark only what gets better.
Crash 1's levels are sorted ahead of time for their fixed camera, so it may need nothing; look first.
