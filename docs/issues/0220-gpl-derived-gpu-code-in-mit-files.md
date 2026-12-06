---
id: 0220
title: GPL-derived GPU code in MIT files
status: open
created: 2026-12-06
---

# 0220 — GPL-derived GPU code in MIT files

Found 2026-12-06 while reviewing plan 0219 step 8 (branch `fan/gpu-registers`): `gpu_registers`, `gpu_read_port` and
`scanline_clock` on that branch, and `gp0_record_tap` already on main, follow Beetle's `gpu.c` (GPL) closely;
`ScanlineClock::endLine` tracks `GPU_Update` almost line for line. psxport is MIT, and copyleft code is never copied
into our files (it may only be pinned and built). The GTE engine (`13847082`) was written from psx-spx instead.

Fix: re-express each of these from psx-spx's GPU chapter (registers, GPUSTAT bits, GP0/GP1 framing, timing) and our
own tests, not from `gpu.c`. `fan/gpu-registers` does not land until its files are re-expressed; `gp0_record_tap`
on main gets the same treatment. `docs/prior-art.md` names the derivation until then.

## Also: the record rasterizer (2026-12-06)

`record_raster_setup.*`, `vram_mirror.*`, `record_geometry.cpp` and `art_scene` name `gpu.c` routines as their
behaviour reference. Each is audited the same way: code that follows `gpu.c`'s structure is re-expressed from psx-spx
and our own testprog checks; matching the hardware's rasterization rules, written independently, stays.

## Registers, read port, clock and tap: resolved 2026-12-06

`gpu_registers`, `gpu_read_port`, `scanline_clock` and `gp0_record_tap`'s FIFO bits and CLUT cache were rewritten
from psx-spx's GPU chapter without `gpu.c` open and landed as one commit, so the derived versions never reached
`main`. Presents identical to main on the Tomba! 2 boot and the Spyro 3 boot, test program checked scenes 0 pixels
differ (plan 0219 step 8). The record rasterizer part above stays open.
