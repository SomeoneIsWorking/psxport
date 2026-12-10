---
id: 0229
title: A declared display height cut a 480i screen to its top half
status: resolved
created: 2026-12-10
---

# 0229 — A declared display height cut a 480i screen to its top half

Found 2026-12-10 giving Tomba! 1 the 224-line fit Tomba! 2 has (psx-tomba `titles/tomba1/docs/issues/0015`).

`GameRuntime::displayHeight()` is the title's scanlines, but `DisplayPresenter::presentedRect` and `scanoutWindow` used
it as rows. Tomba! 1's SCEA card is 640x480 interlaced: two rows a line, so 224 rows showed its top half with the text
pushed to the bottom edge and "Presents" cut.

Fix: `declaredRows` scales the declared lines by the window's rows per line (`windowLines / 240`, or 288 for PAL), so
the card fits its 448 rows.
