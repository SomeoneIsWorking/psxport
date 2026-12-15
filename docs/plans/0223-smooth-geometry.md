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
  the record's depth), never screen pixels.
- Adjacency: within one draw site's run, vertices welded by place; a normal per welded vertex from its faces;
  an edge whose faces turn more than a crease angle stays hard (no smoothing across it), as do texture-seam edges
  whose UVs differ.
- Smoothing: PN-AEN control points from the welded normals, evaluated on the GPU at a fixed level per primitive
  size on screen; colours and UVs interpolate as the original face's.
- Excluded: 2D (sprites, rectangles, untextured screen fills), primitives without places, and draws the title marks
  flat (HUD, text).
- Cost: GPU work only, counted per present (`[perf] gpu`); nothing on the CPU scales with ires.

## Proof

Before/after crops of a character and a rounded prop in Tomba! 2 and Spyro 1, no cracks along welded edges at 8x,
hard edges (crates, buildings) unchanged, the HUD byte-identical.

Sources: Vlachos et al., Curved PN Triangles; NVIDIA, PN-AEN Triangles whitepaper (2010); Boubekeur and Alexa,
Phong Tessellation (2008).
