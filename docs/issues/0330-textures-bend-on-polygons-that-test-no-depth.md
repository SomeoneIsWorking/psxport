---
id: "0330"
title: "Textures bend on polygons that test no depth"
status: resolved
symptom: "above native scale the straight lines of walls and windows kink along each panel's diagonal and swim as the camera moves, with perspective textures on"
state_items: []
tags: [render, perspective]
created: 2026-12-30
updated: 2026-12-30
---

# 0330: Textures bend on polygons that test no depth

Two players of Spider-Man reported it (psx-spider-man 0085).

**Cause.** The planner took a triangle's 1/z plane, which perspective textures need, only for a polygon a title had marked for the depth test.
In both Spider-Man games most of the world is drawn from two sites that are not marked (Clip_outcodes and Project_untranslated), so it kept the
console's flat texture walk though every corner had its depth. Measured on the draw list: inside such a quad both triangles map the texture
alike (median error 0 texels), so only the walk bent it.

**Fix.** Every textured triangle whose corners have depths that differ takes the plane; only a marked one tests with it. For every title, not
only Spider-Man. The control command `drawlist` writes the last frame's draw list, which showed it.

Seen 2026-12-30 in Spider-Man at 1920x1080 on the same frames with the correction off and on: panel lines on near walls are straight.
