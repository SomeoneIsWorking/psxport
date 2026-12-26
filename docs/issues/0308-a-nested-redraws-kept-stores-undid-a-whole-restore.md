---
id: 0308
title: What a redraw inside a replay kept was put back over the packet pool
status: resolved
symptom: a replay whose pool goes back as one copy left old bytes in it where a redraw inside it kept packets; the real picture then missed polygons
state_items:
tags: present, replay, rollback
created: 2026-12-26
updated: 2026-12-26
---

# 0308: What a redraw inside a replay kept was put back over the packet pool

Cause: `WriteRollback::rollBack` hands a run's kept stores to the run outside it. When that one restores the range whole, its
copy is older than those stores, and their old bytes, written after the copy went back, were the replay's own.

Fix: a kept store inside a whole range of the outer run is not handed over. A small program (a run with a whole range, a run in
it that keeps one byte) left the replay's byte before and the first one after.

Seen in Crash 1 with its pool restored whole (scenes 0x0F and 0x2C, objects past the 4:3 edge): a butterfly lost most of its
polygons for one picture; after the fix 241 pictures of three levels equal those of the logged pool. psx-tomba is the other
title that restores its pool whole: 243 pictures of three Tomba! 2 areas are the same with and without the fix.
