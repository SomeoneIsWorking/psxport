---
id: "0315"
title: "Things vanish when a view needs more drawing room than the host store has"
status: resolved
symptom: "in busy views of Tomba 2 with the sea and the extra scenery on, some things are not drawn for a frame"
state_items: []
tags: [render,tomba2]
created: 2026-12-29
updated: 2026-12-29
---

Found in the logs of 2026-12-06 and 2026-12-28 from the Ally: the packets a title adds to a view (`HostPackets`) ran out of words at 294912, and the rest of
the view was left out. The store now holds four times as much; it is memory of the PC and is touched only as it fills. Not seen again is what the
next long session has to show; the refusal still logs an error.
