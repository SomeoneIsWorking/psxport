---
id: 0302
title: The left stick, read as a d-pad, hardly reached the diagonals
status: resolved
symptom: with a controller's stick the character sticks before walking diagonally; diagonals do not match the stick
tags: [input, controller]
created: 2026-12-25
updated: 2026-12-25
---

# 0302 — The left stick hardly reached the diagonals

Reported by Pao-8000 for Crash (psx-crash GitHub 2, a GameSir Nova Lite on Windows).

**Cause.** `steer()` in `runtime/psx/input/host_input.cpp` compared each axis alone with 22000. A round stick pushed fully to 45 degrees
reaches about 23170 on each, so a diagonal held over some 6 degrees and everything around it was a straight push. This reached every game
that reads the stick as the d-pad, and the touch stick. Games that read the stick's own bytes (Crash 2 and 3) were not affected.

**Fix.** Eight equal sectors of 45 degrees once the stick is pushed about half way.
