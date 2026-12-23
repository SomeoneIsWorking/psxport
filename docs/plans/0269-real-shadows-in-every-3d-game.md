---
id: 0269
title: Real shadows in every 3D game
status: planned
created: 2026-12-23
---

# Real shadows in every 3D game

The user asked (2026-12-23) to try giving all the games real shadows: characters and scenery cast their own shape on the
ground and walls from a light, in place of the blob or flat patch the PlayStation draws. Recorded, not started.

## What exists

The framework part is built (`docs/presentation.md`, Shadows; `present::ShadowAim`, `RecordShadowMap`). Spyro 1 casts by
drawing its scene again from the light, Tomba! 2 by placing meshes, in its seaside area only. Both are options.

## What a title needs

1. Depth on its world draws (`DepthTest` marks), so a pixel's place in the world is known. Ambient occlusion (0252) needs
   the same marks: do both in one pass over a title.
2. Its casters placed as meshes. Prefer placed meshes to the second draw from the light: no guest code runs for them, and
   in-betweens follow the blended pose. A title whose models are still drawn by guest code uses the light draw, whose cost
   is measured first.
3. A light direction per level that agrees with the lighting painted into the level. Rooms with a painted ceiling light
   take a light from above with a short, soft shadow; a level where no direction looks right stays without.
4. The game's own blob shadow hidden for a caster while its real one is drawn, and kept everywhere else, since it shows the
   player where a jump lands. Where the light is not overhead, keep a faint blob under a jumping player.
5. One Mods row, "Real shadows", with the same name in every title, off until it has been looked at there.

## Order

1. Tomba! 2: the rest of its areas. Spyro 1: placed meshes instead of the second draw.
2. Spyro 2 and 3, which share Spyro 1's code.
3. Crash 1/2/3 and CTR, then Toy Story 2 and Crash Bash.
4. C-12, Spider-Man 1/2, Tomba! 1's 3D parts and Tekken 3 (two fighters on a flat floor: the simplest scene, and it already
   draws a shadow of the fighter's shape, so check what is gained first).
5. Vagrant Story: its rooms carry painted light per polygon and many small lamps; try one room before committing.

Mega Man X4 is drawn with flat sprites and has nothing that can cast; it is left out.

Each title gets its own plan or issue when it starts, with pictures of three levels and the `[perf] gpu` cost on the Ally.
