---
id: 0289
title: Stops inside the framework that play could reach
status: open
symptom: a game closes with an error line although it could have gone on
state_items: []
tags: [crash, robustness]
created: 2026-12-24
updated: 2026-12-24
---

# 0289: Stops inside the framework that play could reach

Players report closes of the Crash collection. A sweep of every scene in its three games' warp lists reached none of these (psx-crash 0067); they were found by
reading the code. A stop helps whoever works on the port and costs a player the session, so what can go on should, with one error line a run.

**Changed.** `HostPackets::endWalk`: a packet placed before a node the walk never enters is left out of that frame.

Since 2026-12-25 also: a full `HostPackets` store leaves the entry out of the frame, and a guest access past the end of RAM reads 0 or
is dropped (a stray pointer in Tomba! 2's attract demo ended the program there).

**Left**, each to be decided on what going on would show:

- `FrameRecord`: full entries, CLUT or upload pool.
- `GpuDevice::gp0` behind an unfinished VRAM read, and `Gp0RecordTap::desync`.
- `ordering_table.cpp`: `refuseReplacement`, `refuseUnmovable`.
- A VRAM read-back the GPU refuses.
- `FramePresenter` with every record slot held.
