---
id: 0223
title: Smooth geometry
status: in-progress
created: 2026-12-15
---

# 0223 — Smooth geometry

User, 2026-12-15, Fedora: some sort of vertex smoothing for every game.

## Goal

Rounded silhouettes and curved surfaces on the faceted low-poly models, as a player setting (off by default until it
is shown clean on Tomba! 2 and Spyro), in every title through the one record path, with no per-title code.

## Prior art (2026-12-15)

No PS1 emulator or port found that smooths geometry. The techniques are curved PN triangles (Vlachos et al.,
smooth silhouettes from a triangle mesh with per-vertex normals), PN-AEN (adjacent-edge normals, so neighbours do not
crack) and Phong tessellation (cheaper, projects onto vertex tangent planes). Known failure: a hard edge (same
position, two normals) bulges or cracks, so hard edges must stay hard.

## Approach

- Input: a draw's triangles and quads with their unrounded view-space places and depth (`cpu/vertex_places`,
  the record's depth), never screen pixels. A place also keeps the projection that made it (H, OFX, OFY at the
  RTPS/RTPT), so the view position is recovered exactly.
- Adjacency: within one record, vertices welded by model and vertex word (depth within 2%, same projection), across
  draw sites (Tomba! 2 draws one model's quads and triangles from two functions) and texture seams (the point of
  PN-AEN: the curve is the edge's, the texels stay each face's). A normal per welded corner from its faces within the
  crease angle; an edge whose faces turn more than the crease angle stays hard, as does an edge three faces share.
  An open edge (one face) curves only outward on screen, since a face it meets but did not weld would crack.
- Smoothing: PN-AEN control points from the welded normals, evaluated on the GPU. Each edge is cut by its own screen
  bulge (`ceil(sqrt(bulge / 0.25 px))`, at most 6) and every grid point on an edge lands on one of that edge's cuts,
  evaluated from its lower welded vertex, so both faces place it bit for bit (no T-junction, no crack); a straight
  edge is never cut. Colours and UVs interpolate as the original face's.
- Depth groups and blend tests place a patch as its flat triangle; depth-tested patches write the curved depth;
  shadow receivers shade from it, casters stay flat. In-betweens are planned through the same path.
- Excluded: 2D (sprites, rectangles, untextured screen fills), semi-transparent and mask-tested draws, primitives
  without places, and draws the title marks flat (HUD, text).
- Cost: GPU work counted per present (`[perf] gpu smooth triangles`); the CPU mesh build is linear in the record's
  polygons, never in ires.

## Proof

Before/after crops of a character and a rounded prop in Tomba! 2 and Spyro 1, no cracks along welded edges at 8x,
hard edges (crates, buildings) unchanged, the HUD byte-identical.

## Status

Built 2026-12-15 (`presentation.md` Smooth geometry), default off. Shown on Tomba! 2's fishermen's town (Tomba, the
egg, the door frame and ground round; the windmill's beams and the house walls unchanged; no sky or sea through the
welded meshes) and Spyro 1's Artisans (Spyro, the fairy, the gnorcs; the stone walls unchanged; in-betweens smoothed
alike), two runs of one binary identical either way, smoothing with no curved edge identical to off. Spyro's pause
HUD and menu (bevelled 3D glyphs, all creases) have no pixel changed. Open: a play check before it defaults on, and
the draw count a smooth run's scissor adds.

Sources: Vlachos et al., Curved PN Triangles; NVIDIA, PN-AEN Triangles whitepaper (2010); Boubekeur and Alexa,
Phong Tessellation (2008).
