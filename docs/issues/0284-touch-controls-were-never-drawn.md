---
id: 0284
title: The touch screen's buttons were not drawn, only their presses worked
status: resolved
symptom: a touch on the window makes no button appear; opening a menu can leave a dark bar in the top left corner
state_items: []
tags: [input, touch, ui]
created: 2026-12-24
updated: 2026-12-24
---

# 0284: The touch screen's buttons were not drawn

Seen on C-12 while its touch layout was made (plan 0282): touches worked, the picture held no buttons.

**Cause.** Since b591d739 (issue 0222, 2026-12-06) `RmlRenderInterfaceGpu` uploads a frame's geometry in one submit at the frame's end,
and `ReleaseGeometry` drops a buffer's upload that has not gone yet. `TouchPainter` compiles, draws and releases each button inside
one frame, so none of its uploads ever went. No published release has an Android build, so no player had it there; a
Windows or Linux PC with a touch screen did.

**Fix.** A buffer released inside a frame is kept until the frame's upload is sent, and freed then.
