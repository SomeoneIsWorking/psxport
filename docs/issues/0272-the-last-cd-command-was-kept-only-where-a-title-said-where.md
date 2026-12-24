---
id: 0272
title: The last CD command was kept only where a title said where
status: resolved
symptom: a title's music never starts, never loops, or runs on into the next track's
tags: cd,music,libcd
created: 2026-12-23
updated: 2026-12-24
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

### Reopened 2026-12-24: the first version did nothing for the titles that replace `CD_cw` itself

The finder also read the routines `CD_cw` calls and gave up when they disagreed. `CD_flush` and the interrupt service
store two completion flags at constant addresses with the same alignment (C-12: 0x800EF194 and 0x800EF195), so it found
nothing for C-12, Crash Bash, CTR, Tomba! 2 and Toy Story 2 (psxport 1928f794 to the fix). Spyro 1 and Spider-Man 1
fell back on the addresses they pass. An entry that is `CD_cw` now answers for itself.

Run with the fix, music recorded with `PSXPORT_WAV`:

- C-12 logs 0x800EEED0. Mission 2's track starts and repeats, as loud over time as before the fix.
- CTR logs 0x8008C434. The menu, a race and Aku Aku's speech sound, and the adventure hub's track repeats every 25 s.
- Tomba! 2, old and fixed build: the same loudness through the title, the opening and the first field. It sent no command
  through `CD_cw` in that run or in a boss fight, so the finder never ran.

Only read, by a script with the finder's rule over the executables, with the entries each title replaces: Crash Bash
0x8006DBCC, Tomba! 2 0x800ABFD4, Toy Story 2 0x800A0820, Spider-Man 1 0x800B3B2C, Spyro 1 0x80074E50. Spyro 2
(0x80066718), Spyro 3 (0x8006B580) and Crash 1/2/3 (0x800555BC, 0x8005C7E8, 0x8005DE68) keep the address they had.

A title that binds its own function over a command entry gives the finder nothing to read. Vagrant Story passes the
addresses (0x80032214, status 0x80032208) since 2026-12-24; its music is as loud over time as before. Tomba! 1 binds
`CdControl`, `CdControlF` and `CdControlB` itself and passes them too (0x80096008, status 0x80095FFC): old and new build
play and repeat the same tracks in the opening, area 0 and area 2. Nothing calls its `CdLastCom` (0x8006479C) by `jal`.

Shown in Spyro 2, in play: v0.3.1 records silence and restarts the track every five seconds; the fixed build
plays on (`scratch` run of 2026-12-23, state 7, loudness 2,100 to 3,300 in every 10 s), and starts the track again when
its end is moved to just ahead. Spyro 3 finds the same address as its executable holds.
