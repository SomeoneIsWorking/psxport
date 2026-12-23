---
id: "0262"
title: The README and the setup screen list each accepted disc's CRC32
status: in-progress
created: 2026-12-22
---

The user's rule for every port (2026-12-22): the README and the setup screen list the CRC32 of each game file the port
accepts, so a player can check a dump. For a disc it is the CRC32 of the raw data track (2352-byte sectors), not of a
CHD, and the text says so.

## Design

- One identity table per title: `titles/<t>/executable.json` gains the data track's CRC32 and size. The generated
  catalog, the setup screen, the README list and `recomplauncher.json` all come from it.
- The value is computed once from the user's own disc and compared with Redump's before it is written down.
- The port keeps accepting a disc by its executable's identity; the CRC is for the player to compare.
- Each title carries it from its next release after 2026-12-22. The v0.3.0 releases in hand do not wait for it.

## Progress

- 2026-12-23: `TitleIdentity::discCrc32`; the setup screen names it when a title has one. Vagrant Story has it (EB695A2E, 319,151
  sectors, computed from the user's disc and equal to the published dump's), in its README too. The other titles are to do, and
  so is the one table that both would come from.
- 2026-12-23: Mega Man X4 (84774766) and Toy Story 2 (5942DB1F, 269,186 sectors, equal to the published dump's) have it.
- 2026-12-23: Spyro 1 (D5E11056), Spyro 2 (BC8734F8) and Spyro 3 (B515DD0D) have it, each equal to the published dump's.
- 2026-12-23: every other title has it, each equal to the published dump's: Crash 1 to 3 (41B5F211, 395C0916, 05E3012B), C-12
  (C6EF3D1F), Spider-Man 1 and 2 (BF1C7EFF, CBEE4C23), Tomba! (B00ECB0D), Tomba! 2 (1FB8C151), CTR (9A742438), Crash Bash
  (69A6CD83), Tekken 3 (8131AF42). Players get it with each title's next release. Left: the one table for the README and the
  setup screen.
