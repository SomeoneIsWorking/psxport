---
id: 0230
title: Record presents copied more pixels than they drew
status: resolved
created: 2026-12-10
---

# 0230 — Record presents copied more pixels than they drew

User, 2026-12-10, playing Tomba! 2 on the Ally: performance is poor (psx-tomba issue 0105). The GPU meter
(`[perf] gpu`, per record present) showed about 20 Mpx copied against 11-15 Mpx drawn. The Ally is most likely
GPU-bound, so the copies were the big waste.

## Attribution

Each `copyTexture` was tagged by its caller for one measurement build (not kept). Fedora, unpaced, ires 0 (8x),
fps60, sink 3840x2160, 240 logic frames after a warp. Mpx per present, mean:

| copy | town | sea | forest | fire | falls |
|---|---|---|---|---|---|
| snapshot refresh (`execute`) | 6.5 | 23.0 | 2.8 | 5.6 | 13.9 |
| in-between seed from `before` | 9.4 | 13.8 | 4.7 | 4.9 | 13.8 |
| `before` kept from the image | 5.1 | 9.7 | 3.3 | 3.2 | 9.7 |
| canvas interior, in-between | 4.6 | 4.6 | 4.6 | 4.6 | 4.6 |
| canvas interior, record | 3.4 | 3.4 | 3.4 | 3.4 | 3.4 |
| canvas margin strips | 1.5 | 1.5 | 1.5 | 1.5 | 1.5 |

There were two causes:

- **One bounding rect per batch.** `RecordPlaneBatch::dirty` was the bounds of everything the batch wrote. Tomba! 2
  draws its 320-column buffer at x 0 and, in the same batch, updates texture pages out to x 1024. Its dirty rect
  covered 1024x240, and the image's before, in-between and snapshot copies all copied it. A sea present copied
  0,0-1024,256 and 320,256-1024,496 where 320x240 changed.
- **Canvas interiors copied every present.** A margin canvas's buffer columns were copied from the image after every
  record (`copyInteriors`), and whole after every in-between, although only the present ever read them there.

## Fix

- The planner keeps what a batch writes as a `RectRegion` (`batchWrites_`, at most four rects). `RectRegion::add`
  returns early for a rect inside one it already keeps.
- A margin canvas's buffer columns stay in the image. `RecordPicture::interior` names the image or the in-between
  image. The present reads those columns from it (`PresentInputs::inner_*`, `PresentPlan::inner`, `present.frag`
  `u_inner`); every present pipeline binds the second sampler (`drawFullscreen` and `PresentClip::recordDrawn` take
  sampler spans). A capture of the canvas takes them from the image. A record shot copies them in first
  (`RecordRasterizer::download`). A new canvas is only cleared (`clearCanvas`).

## Measured

Same recipe, median per record present, before → after (`psx-tomba/scratch/copies/`):

| scene | copied Mpx | copies | syncs | draws | shaded Mpx |
|---|---|---|---|---|---|
| Coal-Mining Town (2/0) | 28.5 → 12.3 | 12 → 9 | 1 | 9 | 13.6 |
| fishermen's shore, sea (0/0) | 59.0 → 6.5 | 39 → 13 | 26 | 606 | 23.1 |
| forest entrance (6/0) | 17.4 → 7.7 | 9 → 8 | 2 | 13 | 21.3 |
| Pipe Area, fire (1/0) | 22.2 → 10.8 | 13 → 9 | 3 | 12 | 13.8 |
| Waterfall of the Heavens (0/1) | 50.1 → 11.4 | 26 → 15 | 6 | 211 | 25.1 |

Draws, syncs and shaded pixels are unchanged. The present image after each run's window and at four presents past it
matches main's in every scene: two runs of each build, which also match each other (`identity.txt`).

## Left

- `before` and the in-between seed now each copy one buffer per record (about 2.5 Mpx a present at 8x).
- The town, fire and falls snapshot refreshes (4-5 Mpx) are texture pages the record writes and then samples.
