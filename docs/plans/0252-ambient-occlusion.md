---
id: 0252
title: Ambient occlusion
status: planned
created: 2026-12-22
---

# Ambient occlusion

The user asked for ambient occlusion (2026-12-22): soft darkening where surfaces meet (feet on ground, wall corners,
under ledges). Recorded, not started.

## Design to start from

- A post pass over the record picture, from the depth the marked world draws already leave (`docs/presentation.md`,
  Depth). Only pixels a `DepthTest` mark wrote have depth; HUD, text, skies and unmarked draws take none and cast none.
- It darkens the 3D scene before the draws that lie over it (HUD, fades, translucent effects), so it belongs inside
  the record rasterizer's stages, beside the sun shadow pass, not after the finished picture.
- One Mods row in every title that marks depth (`mods.offerNativeDepth`), off by default until it has been looked at
  in each title. An in-between frame gets it from its own depth, so it never flickers between real and blended frames.
- Cost is measured with the `[perf] gpu` lines on the Ally before a default is chosen.
