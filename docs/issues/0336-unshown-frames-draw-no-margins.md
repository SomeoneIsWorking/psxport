---
id: "0336"
title: "What a frame draws without being shown stops at the 4:3 edges"
status: resolved
symptom: "a picture the game darkens or copies over several unshown frames keeps its old sides at 16:9"
state_items: []
tags: [widescreen,presentation,spiderman2]
created: 2026-12-31
updated: 2026-12-31
---

Found on Enter Electro's game over screen (psx-spider-man 0088): the middle is darkened, the strips beside it stay bright.

Cause: `FramePresenter::commitUnpresented` sealed its record without `setWindows`, so the record's margins were 0 on both sides. The recolour
rows of the exit tint run over seven such frames, and no margin canvas took them. Every title that commits unshown frames has it.

Fix: the record takes `frameWindows`, as a shown one does.

Seen fixed on that screen: darkened over the whole 16:9 picture (2026-12-31).
