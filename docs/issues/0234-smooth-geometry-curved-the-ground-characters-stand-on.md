---
id: 234
title: Smooth geometry curved the ground characters stand on
status: resolved
created: 2026-12-15
updated: 2026-12-15
---

# 0234 — Smooth geometry curved the ground characters stand on

Checking plan 0223 (smooth geometry, `164ba6af`) on Tomba! 2 and Spyro 1 with the setting on: Tomba! 2's town
ground bulged up around Tomba, so his feet sank into it and his shadow blob was cut; Spyro's Artisans terrain and its
stone border bent the same way; and sky opened through Tomba! 2's leaf canopies in thin slits between leaf clusters.

## Cause

`RecordSmoothing` welded and curved every opaque 3D polygon, the world mesh included. A title's world mesh is the
surface its collision is built on: the guest places feet, shadows and props on its flat polygons, so curving it moves
the drawn ground off the one the game stands things on. Tomba! 2's canopies are world draws too, leaf cards whose
outline is their texture's; curving them moved the opaque texels apart.

## Fix

The world mesh keeps its facets. The rule is the one each title already RE'd for native depth: the draw functions it
marks `DepthOrder::Polygon` (`depth_test.h`: a terrain mesh sorted per polygon) are its world mesh (Tomba! 2's ground
loop `0x801401B8` and its world-object sites, Spyro's terrain drawers); `DepthTest::drawsWorld` names them and
`RecordSmoothing` refuses them (`smooth` channel: `world N`). Characters and props (`Model`, `Object` and unmarked
draws) still round.

Proof (ires 0, fps60, 3840x2160, unpaced, Tomba! 2 town and Spyro 1 Artisans states at frame 90): with it off the
pictures are byte-identical to before across three runs each; with it on, two runs each match each other, the world
refusals are Tomba! 2 274 of 392 welded polygons and Spyro 706 of 1161, and against the off picture only the
characters, the windmill and Spyro's round platform still differ. Tomba's feet and shadow and the canopy edges
match the off picture (psx-tomba `scratch/fwcheck/crop_feet3.png`, `crop_gap3.png`).
