---
id: 0195
title: The save-state clock truncates after 127 seconds
status: resolved
created: 2026-10-28
updated: 2026-12-22
---

# 0195 — The save-state clock truncates after 127 seconds

Status: resolved 2026-12-22 (found 2026-10-28). Owner: `frame/emulated_time.h:EmulatedTime::q32`.

## Observed
`EmulatedTimeQ32` holds the Q32 clock and display boundary as `uint64_t`, so `q32()` drops every bit above 2^64: a
Q32 value passes 2^64 at 2^32 guest ticks, 126.8 s of guest time. A field digest that read the boundary through
`Timing::clockSnapshot()` wrapped at C-12 step 3838 (`scratch/dispatch-cost/c12-replay-grid2/`); the digest now reads
`Timing::displayBoundaryTicks()`.

## Why it matters
A save state taken past two minutes restores `now` and the display boundary modulo 2^32 ticks
(`state/device_bus.cpp` writes them as `u64`), so the restored clock, HSync count and every device deadline jump back.

## Fix
`EmulatedTimeQ32` holds both readings whole, and `device_bus.cpp` layout 11 writes their high halves after the fields it
had. Layouts 8 to 10 still load, with the low 64 bits they carry.

## Shown (2026-12-22)
Tomba! 2 from boot, saved at guest tick 4,478,696,825 (past 2^32), run on to 4,681,965,113 and loaded: the next field
carries on from the saved tick. Before the fix it would have restored 183,729,529.
