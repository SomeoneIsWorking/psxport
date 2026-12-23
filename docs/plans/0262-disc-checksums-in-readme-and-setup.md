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
