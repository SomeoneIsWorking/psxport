---
id: 0272
title: The last CD command was kept only where a title said where
status: resolved
symptom: a title's music never starts, never loops, or runs on into the next track's
tags: cd,music,libcd
created: 2026-12-23
updated: 2026-12-23
---

# 0272 — The last CD command was kept only where a title said where

The user noted on 2026-12-23 that the same music defect came back in port after port and was fixed in each one.

## Cause

`StockLibcd` replaces libcd's command-send routine `CD_cw`, which also writes down the last position, mode and
command. psxport wrote them only when the title passed their addresses, and a title that did not lost
`CdLastCom()`. Games drive their music with it: they take the drive's position for a track's only while the last
command is GetlocP, and end, loop or resume the track there. Found one title at a time: Spyro 1 (0154), Mega Man X4
(its 0062), Spider-Man 1 (its 0053). It is bookkeeping, not drive timing: the position itself was right.

Read on 2026-12-23 from every title's executable: besides those three, Spyro 2 and CTR read it from their own code.
Spyro 2's music had none at all: it waits for `CdLastCom() == CdlNop` before it raises the volume, so it stayed at zero
and restarted the track every 300 fields. The same routine reads `CdStatus()`, which psxport never wrote either. CTR uses it to see a pause's seek finish. Spyro 3 reads it too, but its
`CdControlF` still runs the guest's `CD_cw`.

Toy Story 2's (its 0081) was another cause, the replaced CdGetSector, removed since.

## Fix

`findStockCommandWorkArea` reads the addresses out of the title's own `CD_cw`, reached from whichever command entry the
title replaced. libcd keeps the six bytes together with the drive status twelve before them, the same in all fourteen
titles read, and `CD_cw` stores the last two at constant addresses. The status is written with each answer, as libcd's
interrupt service does. A title
passes them only when it replaces no command entry (Mega Man X4).

Shown in Spyro 2, in play: v0.3.1 records silence and restarts the track every five seconds; the fixed build
plays on (`scratch` run of 2026-12-23, state 7, loudness 2,100 to 3,300 in every 10 s), and starts the track again when
its end is moved to just ahead. Spyro 1 and Spyro 3 find the same addresses as their executables hold.
