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

Audit (2026-12-06):

- Translations, now re-expressed from psx-spx's GPU chapter:
  - `adjustUv` followed `gpu_polygon_sub.c` `Calc_UVOffsets_Adjust_Verts` step for step. It is now `mirroredTexels`:
    plane gradients by Cramer's rule, the mirrored-blit offset (an upscaling idea from parallel-psx, MIT), and the
    one-row strip rule stated as rows.
  - `sortTriangle` copied `DrawTriangle`'s `cvtemp` sort and core-vertex bit shuffle, and `calcis` copied `CALCIS`.
    `frameTriangle` now takes the leftmost vertex with its tie rule, and the area is the plain cross product. The
    gradients no longer need sorted vertices, because the numerator and denominator change sign together.
  - `addTriangle`'s base, bias and step setup followed `DrawTriangle`'s `ig`/`AddIDeltas`. It is rewritten as one bias
    table and one origin per channel.
  - `lineDivide` and the `addLine` walk followed `gpu_line.c`. They are now `lineStep` and a closed-form position and
    colour for each step.
  - `record.frag` `blend` was `PlotPixelBlend`'s packed-carry arithmetic. It is now psx-spx's per-channel B/2+F/2, B+F,
    B-F and B+F/4, clamped.
- Independent code that only named `gpu.c` routines as references, with its comments now citing psx-spx:
  `vram_mirror.*` (the mask test, the 128-pixel copy runs and the wrap are the device's facts in our own drawn-pixel
  structure), `record_geometry.cpp`, `art_scene.*`, the texture window, the sprite walk and the texel/CLUT read.
- Shown unchanged: the new and old setup helpers were compared on the Ally over 80M random triangles and every
  blend input with bit 15 set. Tomba 2 town and Spyro 3 boot presents and `bench.py check` are in the landing commit.

Remaining: the integrator's part (`gpu_registers`, `gpu_read_port`, `scanline_clock`, `gp0_record_tap`).
