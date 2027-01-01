---
id: 0346
title: Lava a title can draw
status: in-progress
created: 2026-12-31
---

# 0346 — Lava a title can draw

`present::LavaShade` beside `FlameShade`: a title's triangle filled by `record.frag` (`RECORD_LAVA`) with a pattern that lies on its
ground, changes and scrolls with the title's ticks, never repeats and takes the title's colours. Opaque, in its slot. It fades out what is
finer than a pixel. Nothing draws it until a title inserts one. First user: Tomba! 2's "Better lava" (psx-tomba plan 0183).

## Cost

The noise's integer hashing was nine tenths of it, so its lattice is a texture now (`render/lava_lattice.*`, 128 x 128 points and 32
layers). Tomba! 2 on the Ally at 1080p, record draw a present: trolley entrance (1/3) 8.5 to 3.2 ms, mine 5.3 to 4.1 ms. The pattern looks
the same but is another random one.

## Left

- The pattern's numbers are fitted to Tomba! 2's mine; a second lava (its arena A0A) may need them in the entry.
