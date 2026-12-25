---
id: 0303
title: The character walks where the stick points, in games that only knew a d-pad
status: planned
created: 2026-12-25
---

# 0303 — Walk where the stick points

The user wants better analog controls across the games (asked before 2026-12-25, repeated then). Done so far: games whose own code reads
the DualShock's stick get it, C-12's aim is smooth (psx-c12 0002), and the stick's eight directions are equal (0302).

Left: a game that moves its character by the d-pad alone has eight directions, whatever the stick does.

1. List, per title, whether its movement reads the stick's bytes or the d-pad. Known: Crash 1 the d-pad, Crash 2 and 3 the stick, but in
   sectors of 45 degrees.
2. In each 3D game of that kind, give the movement code the stick's own angle, and its push as speed where the game has a walk and a run.
   Crash 1, 2 and 3 come first. Side-scrollers and fighting games keep directions.
