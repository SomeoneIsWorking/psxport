---
id: "0334"
title: "Painted skies bend at polygon edges"
status: resolved
symptom: "the sky's colour bands kink where its polygons meet and shift as the camera turns; walls shaded by vertex colours do the same"
state_items: []
tags: [render,perspective,user-report]
created: 2026-12-31
updated: 2026-12-31
---

Source: psx-spider-man GitHub issue 3, after v0.5.1: most of the warping is gone, but the sky still warps.

**Cause.** 0330 gave straight textures to every polygon whose corners have depths, but vertex colours were still stepped evenly across the
screen, the console's way. On a slanted polygon the colour halfway across is then the wrong one, so two neighbours disagree on how a band runs
and it kinks at their edge. Spider-Man's skies are colours alone, with no texture, so nothing else hid it.

**Fix.** With the `perspective` setting on, a shaded polygon with depths, textured or not, carries its colours at its corners
(`RecordShape::colours`) and blends them over depth as its texels are. A polygon with an unknown depth, and the setting off, keep the console's
sums. The curved patches of Smooth shapes weighted their corners by the wrong side of the depth, which is corrected with it.

A corner the title places exactly on its near limit (Spider-Man's cut walls, psx-spider-man 0085) now counts as having a depth too.
