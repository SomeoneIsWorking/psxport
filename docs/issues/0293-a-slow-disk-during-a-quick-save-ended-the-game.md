---
id: "0293"
title: A slow disk during a quick save ended the game
status: resolved
symptom: exit code 134 as F5 saves
state_items: []
tags: [host, saves, watchdog]
created: 2026-12-24
updated: 2026-12-24
---

# 0293 — A slow disk during a quick save ended the game

Tekken 3 ended once with exit 134 on F5 (psx-tekken-3 issue 0041). 134 is not SIGABRT here: the only `_Exit(134)` is the frame watchdog's, when
no picture came for 3 seconds in a hidden run, or 30 in a shown one (0263). It kept counting while the save waited for the disk, so every
game with quick saves had this, and every other file the port writes or reads in play.

Fix: `platform::DiskWait` holds the watchdog off while `Fs::writeFile` and `Fs::readFile` wait for the disk, and for the renames of a quick save.

Shown on the Ally, 2026-12-24, with Tekken 3 hidden and the save's file a pipe that nobody read for 16 seconds: before, the game ended with 134
after 3 seconds ("STUCK"); after, it waited, saved, and went on to
play, save and load again.
