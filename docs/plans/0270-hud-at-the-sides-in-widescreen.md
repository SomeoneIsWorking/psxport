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
An element with a drawing area of its own (C-12's visor panel, Vagrant Story's map) takes it along: moving its E3/E4 packet
puts the clip at the drawn picture's edge. An element that slides in from off screen starts beyond the wide picture's edge.

| Title | State |
|---|---|
| Crash Bash, CTR (races and adventure hub), Tomba! 1, Tomba! 2, Spider-Man 1/2, Mega Man X4, Toy Story 2 | has it (each title's HUD anchor) |
| Crash 1/2/3 | has it (psx-crash plan 0063, `crash::HudPlacement`): fruit, lives, boss health bars, vehicle gauges and the time trial clock at the sides; the crate count and tokens stay in the middle |
| Spyro 1/2/3 | has it (each title's `hud_anchor`): the counters, and each level's own HUD (flights, speedways, bosses, map) since psx-spyro issue 0281 |
| Tekken 3 | has it, decided with 16:9 pictures of its fight modes: the bars, names, round marks and texts are one block around the timer and stay; Tekken Force's progress bar spans the centre and stays; Tekken Ball's two charge gauges move to the bottom corners (`game/widescreen/ball_gauges`) |
| C-12, Vagrant Story | has it (`game/render/hud_anchor`, `game/render/battle_hud`), the clip of an element that has one included |

Next step for each remaining title is a 16:9 picture in play, then its anchor and a new README picture.
