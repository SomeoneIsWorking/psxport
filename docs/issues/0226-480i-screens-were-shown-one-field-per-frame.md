---
id: 0226
title: 480-line interlaced screens were shown one field per frame
status: resolved
created: 2026-12-10
---

# 0226 — 480-line interlaced screens were shown one field per frame

## Observed

The user, 2026-12-10, Fedora: Tekken 3 has widescreen and interlacing problems. Every Tekken 3 screen past the boot card
and the movie is 368x480 interlaced with E1 bit 10 clear: attract, title menu, character select, load, stage
intro and fight (`disp` at each mode change). The device skipped the displayed field's rows (`skipRowParity`) and
`RecordRasterizer::selectField` showed the field just drawn, each row doubled over its pair, so every edge stepped
in two-row bands at any internal resolution. That path also cost about 253 texture copies and 58 Mpx of copies
per present at ires 0 and a 3840x2160 sink (`[perf] gpu`), three times the pixels shaded.

## Cause

Field-at-a-time drawing is the console's: a display shows one field while the GPU draws the other. A port that
draws at a multiple of the native resolution and presents whole frames has no use for it.

## Fix

Drawing is progressive, as DuckStation's "disable interlacing": the record path draws every row whatever the
display's field, and a 480i screen is presented as the whole 480-line frame. `skipRowParity`, the skip op flags,
the mirror's fill skip, `FrameRecord::undrawnRowParity`, `RecordRasterizer::selectField` and its woven picture are
gone; GPU state layout 15. The scanline clock still turns fields, so GPUSTAT bits 13 and 31 read as before.
Screens at 240 lines never skipped rows and draw as before.

## Shown

psx-tekken-3 issue 0024: two runs at ires 0, fps60, 16:9, sink 3840x2160 match each other pixel for pixel at the
same frames; the fight's edges are full resolution (`scratch/t3fix/interlace_fight_before_after.png`); copies per
present 253 -> 11, copy pixels 58 -> 35 Mpx, render-thread work 23.3k -> 13.6k Minsn per run. Tomba 2 and Spyro
build against it and boot to 240-line pictures.
