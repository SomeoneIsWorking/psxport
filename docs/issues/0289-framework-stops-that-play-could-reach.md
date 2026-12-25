---
id: 0289
title: Stops inside the framework that play could reach
status: resolved
symptom: a game closes with an error line although it could have gone on
state_items: []
tags: [crash, robustness]
created: 2026-12-24
updated: 2026-12-25
---

# 0289: Stops inside the framework that play could reach

Players report closes of the Crash collection. A sweep of every scene in its three games' warp lists reached none of these (psx-crash 0067); they were found by
reading the code. A stop helps whoever works on the port and costs a player the session, so what can go on should, with one error line a run.

**Changed.** `HostPackets::endWalk`: a packet placed before a node the walk never enters is left out of that frame.

Since 2026-12-25 also: a full `HostPackets` store leaves the entry out of the frame, and a guest access past the end of RAM reads 0 or
is dropped (a stray pointer in Tomba! 2's attract demo ended the program there).

Later that day: a full `FrameRecord` leaves the rest of the frame out, a replacement or move that does not fit its packet is left out,
a GP0 word behind an unfinished VRAM read ends the read, a sprite that does not decode is not recorded, and a packet chain that leaves
its memory ends there. A title whose packet pool runs out can hand its packets to the host (`HostPackets::takeOver`, psx-tomba 0188).

Last, also on 2026-12-25: a VRAM read-back that is refused leaves the older pixels and is asked again; a read-back image that lost its
place in the record chain is made anew; the replay's reads and writes outside its memory read 0 or are dropped; an aspect the settings
file holds wrong matches the display. `FramePresenter` cannot run out of record slots: it has two more than can be held at once.

**Kept as stops:** a graphics device that is lost or out of memory, guest faults, and mistakes in a title's own set-up code.
