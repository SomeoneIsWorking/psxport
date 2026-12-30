---
id: "0335"
title: "A piece moved past the screen word's range is drawn across the whole picture"
status: resolved
symptom: "striped bands flash at the left and right sides of the wide picture, or a shape beside the picture is stretched"
state_items: []
tags: [render,gte,widescreen,regression,user-report]
created: 2026-12-31
updated: 2026-12-31
---

Source: psx-crash GitHub issue 8: the warp room's door vortex blinks at the sides in v0.4.1. Seen there on the disc: not in v0.3.11, in v0.4.1.

**Cause.** A title that draws its objects again with the picture moved aside moves their packets back (`collectMoved` in psx-crash, `ViewMargins`
in psx-crash-team-racing). A corner past column 1023 then wraps in the GPU's 11 bits, and `ProjectedVertex::steppedTo` moved its exact place
along with the wrap, 2048 columns off. Until 0332 such a triangle was thrown away for its size; 0332 draws projected corners at any distance, so
it became a band across the picture, seen in the margins.

**Fix.** `steppedTo` takes the short way round, so the place stays where the corner lies, and `applyPlace` accepts a place that is whole turns of
the 11 bits from its word. The piece is drawn where it belongs.
