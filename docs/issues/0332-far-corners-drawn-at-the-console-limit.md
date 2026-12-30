---
id: 0332
title: Near walls bend because far corners stop at the console's screen limit
status: resolved
symptom: a wall or floor right beside the camera bends or swims while the camera turns, or drops out
state_items: []
tags: [render, gte, all-titles]
created: 2026-12-30
updated: 2026-12-30
---

# 0332: Corners past the console's screen limits

Found with psx-spider-man 0085 (GitHub issue 2 there, v0.5.0).

**Cause.** The GTE's screen words hold -1024 to 1023. The exact place kept beside each word was cut to the same range, so a face beside
the camera, with a corner thousands of pixels off the picture, was split, cut or drawn from a corner that was somewhere else. The renderer also
kept the console's rules for polygon size (no more than 1023 by 511 pixels) and 11-bit wrap.

**Fix.** `GteEngine::projectVertex` keeps the place as projected. `applyPlace` gives a drawn vertex that place wherever the projection
really put it there (its depth is over half the focal length; the GTE divides by no less). A triangle whose three corners are all so placed
is drawn whole above native scale: no size limit, no wrap. A polygon with a corner nearer than that keeps the words, as before.
`PlaceWeld` leaves such vertices alone: different corners share one saturated word.
