---
id: 0207
title: a raised latency shows S at the first present
status: resolved
created: 2026-11-14
updated: 2026-12-25
---

# 0207: a raised latency shows S at the first present

Owner: `runtime/psx/frame/frame_presenter.cpp`, `FramePresenter::commitSealed` (`replayAt`), with
`runtime/psx/render/record_rasterizer.cpp`, `RecordRasterizer::show`.

## Observed
CTR, the Crash Cove pad replay, `ires=0`, `fps60=1`, sink 3840x2160, unpaced, `PSXPORT_DEBUG=presentseq`: step 2596
(the post-race load) takes 3 fields, the next intervals raise the latency one field, and fences 2599-2720 show
`t=0 composed=0` then `t=0.5 composed=1`. The order presented is S, then the in-between of S'→S, until a held
interval returns the latency to its least.

## Cause
At latency `lead + fields` the first present's `k` is 0. `replayAt` returns no record for `k < 1`, so the present
falls back to N's own present (S) instead of S', which the image already holds.

## Seen in play, 2026-12-25

Spider-Man 2: Enter Electro, Electro's fight (psx-spider-man 0072): its lightning makes a frame last three fields now and then, and from the
first one the game showed 30 pictures a second until the next cut, each frame S first and then the picture halfway back to S'.

## Fix

`FramePresenter::intervalLatency` keeps the latency below the one that shows S' (`lead + fields - 1`), so a long frame costs one skipped
field and the cadence goes back to `t=0.5`, `t=1`. The November idea, showing S' itself at `k = 0`, would keep a field of latency more after
every long frame and was not needed.

## Shown

Films at 60 pictures a second: Electro's fight 300 of 300 pictures differ from the one before (114 of 330 were repeats), Spider-Man 1 360 of
360. The camera's motion stays even in Tomba! 2 and Spyro.
