---
id: "0341"
title: One setting for steady 3D
status: done
created: 2026-12-31
---

# 0341: One setting for steady 3D

The user on 2026-12-31: perspective correction, steady vertices and the third of that kind (depth) should be one setting, not three.

- `steady_3d`: saved, on by default, `PSXPORT_STEADY_3D` for one run. Its row "Steady 3D" stands above "Smooth shapes" and takes effect
  at the next picture. It covers depth testing, perspective-correct textures and vertices kept at their exact place.
- Off is the console's picture: slot order, affine textures, whole-unit vertices. Vanilla turns it off, Modern and Reimagined on, as an
  ordinary option, so the presets need no special case for it. The redrawn letters still follow the preset.
- The settings `depth`, `perspective` and `steady_vertices` and their variables are gone. A line of theirs in an old settings file is not read.
- No title needs one part without the others: C-12 and Toy Story 2 only turned perspective textures on, which is the default now.
- Someone who had chosen Vanilla before this gets steady 3D and reads Custom once; choosing Vanilla again turns it off.

Seen on 2026-12-31 in Spyro 1 and C-12: the row, on and off at one saved moment, and the presets naming it. It goes out with each title's
next release.
