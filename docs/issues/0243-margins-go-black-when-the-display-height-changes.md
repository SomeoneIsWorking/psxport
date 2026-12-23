---
id: 0243
title: The widescreen margins go black while the display height changes
status: resolved
created: 2026-12-22
updated: 2026-12-23
symptom: at 16:9 the picture beside the 4:3 area is black on every present whose displayed height differs from the last one's, as while a cutscene letterbox opens or closes
state_items: []
---

# 0243 — The widescreen margins go black while the display height changes

Found on Toy Story 2 (psx-toy-story-2 issue 0071, report 20261219-110100): its letterbox takes the displayed height from
240 to 192 rows, a few rows a frame, and the margins are black for exactly those presents.

`RecordRasterizer` found a margin canvas by the exact displayed rectangle. The frame a present shows was drawn before that
rectangle was known, so each new height made an empty canvas after its frame had been drawn.

## Fix

A margin canvas has the rows the title draws, and a present shows the displayed rows of it. It is found when its columns
and reach match and its rows contain the display (`gpu::canvasHolds`), and grows to the draw areas that draw into it
before a record is planned (`gpu::canvasRowsDrawn`, `RecordRasterizer::growCanvases`), so a display that opens again finds
its rows drawn. Neither goes past one field's 256 rows, so two buffers stacked in VRAM never share a canvas, and one never
grows over another. A state carries the canvas's rows.

## Shown (2026-12-23)

Hidden, `ires=0`, `fps60=1`, sink 3840x2160, old and new build on the same saved states, two runs of each build:

- Toy Story 2, report 20261219-110100 with the bars opening: the margins were black on all twelve presents and hold the
  picture on each now. Report 105925, steady: three presents byte-identical.
- Spyro 1, reports 20261218-155816 and 155543, 16:9: three presents each, byte-identical in all four runs.
- Tomba! 2, report 20261220-210137: two of three presents byte-identical; the first has two outcomes, and both builds
  give both. Report 20261218-154437: 15 to 17 of 8.3 million pixels differ, the same ones in both runs, all in the left
  margin. Each takes the colour of the texel beside it, a tie at a texel edge (likely the taller canvas's rounding, not
  traced). Nothing is missing or moved.

## Regression: two buffers that share edge rows (2026-12-23)

The first form dropped every canvas that overlapped a new one, on the belief that a title's two buffers never share
pixels. Spyro 2 and 3 show 240 rows from row 0 and from row 228, so each present dropped the other buffer's canvas and
both games were shown at 4:3. Found on the unpublished Spyro v0.3.1 package. A canvas is now dropped, and a growth
refused, only when one buffer lies within the other (`gpu::sameBuffer`): one buffer at two heights.

Shown hidden at 16:9: Spyro 1, 2 and 3 fill the screen from the title into play, and Toy Story 2's report
20261219-110100 keeps its margins while the bars open.
