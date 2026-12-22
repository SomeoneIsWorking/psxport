---
id: "0262"
title: The README and the setup screen list each accepted disc's CRC32
status: planned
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
