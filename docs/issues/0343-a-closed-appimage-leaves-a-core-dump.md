---
id: 0343
title: An AppImage closed from outside leaves a core dump
status: open
created: 2026-12-31
updated: 2026-12-31
---
# 0343 - An AppImage closed from outside leaves a core dump

A launcher that ends a game by stopping its whole scope (openSU on the Ally does) left a core dump of Toy Story 2 twice on 2026-12-31, at 21:56 and
22:05: SIGBUS, `BUS_ADRERR`, inside `_Unwind_Backtrace` called by the crash handler (`captureBacktrace`).

## What the dumps show

The program and its libraries are pages of the AppImage's FUSE mount. Stopping the scope also ends the process that serves the mount. From then
on any page not yet in memory cannot be read, and touching one is a SIGBUS. The unwinder's first use touches several (`_Unwind_Find_FDE`).

Likely, not proved: the game itself met such a page first while closing, the handler took that SIGBUS, and met the next one itself.

The game was being closed already and writes its saves inside its own turn, so nothing is known to be lost; it costs a dump and a few seconds.

## Next

On SIGBUS with `BUS_ADRERR` at an address inside the program's own mapped files, end at once with no report: the handler cannot rely on its own pages then.
The handler's own path would have to be in memory beforehand (`mlock` of its pages, or a first call of `backtrace` at start).
