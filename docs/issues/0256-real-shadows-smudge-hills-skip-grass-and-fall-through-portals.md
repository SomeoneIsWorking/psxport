---
id: 0256
title: Real shadows smudge distant hills, skip added grass and fall on portal views
status: resolved
symptom: Shadows come and go on far slopes; added grass is lit inside a shadow; letters throw shadows on the sky seen through a portal; the player draws over the grass in front of him
state_items: []
tags: [render, shadows]
created: 2026-12-22
updated: 2026-12-22
---

# Real shadows smudge distant hills, skip added grass and fall on portal views

The user's reports are on Spyro 1 and their causes are in psx-spyro issues 0269 to 0272. This is what psxport lacked:

- `ShadowLight::grazing` and `behind`: surfaces nearly parallel to the light take no shadow, and casters behind the
  light's camera count.
- Ground cover takes shadows at any slope.
- `DepthTest::mark(..., shadowed = false)` for a view through a portal.
- `DepthTest::standsAmidCover` with a tested `CoverRun`: the blades in front of a model sorted nearer than he lies.

A title that uses none of them draws as before: Tomba! 2 with sun shadows on, stepped to the same frames in two areas,
gave the same pictures in three runs of each build.
