---
id: 0278
title: In-betweens were dropped while the GPU was only waiting for the display
status: resolved
symptom: a 30 fps title with 60 fps on shows about 30 pictures a second for long stretches on a fast Windows PC; the game itself keeps its speed; setting the screen to 60 Hz changes nothing
state_items: S013
tags: windows,pacing,present,interpolation
created: 2026-12-24
updated: 2026-12-24
---

# 0278 — In-betweens were dropped while the GPU was only waiting for the display

The second log of the player report 227824 (Tomba! 2 v0.3.0, Windows, RTX 3070, the screen now at 60 Hz).

## What the log shows

- Every logic frame took its two fields: the game kept up. It ran 15,600 guest instructions a frame, so the
  interpreter (0277) cost it next to nothing.
- 6,754 presents were planned and 4,498 reached the window, and the interval p50 is 32.5 ms: in half the run the
  in-between was missing.
- `missed=47%, longest_miss_run=1443` says nothing: the meter counted held fields in refreshes of the screen, so at
  165 Hz every normal present was a miss, and the player changed the screen during the run. It counts fields now.
- No `sinkidle` line: the window always gave an image.

## Cause

Read from the code; no Windows machine with that driver was at hand. `RenderState::dropsInBetween` skips an in-between
while the GPU is still on the last present, and it read the fence of the newest submit, which is the show's. A show waits
for the display to hand its image over, which a driver may do only at a refresh, so the fence can stay open with the GPU
idle. The next in-between is built right after that show goes out, so there is no time for it to close.

## Fix

(Since 0349 it reads the build before the last.) The rule reads the fence of the last build, the submit that draws the picture. A GPU that is behind still has that one
open, since a build goes out most of a frame before the next in-between.

The run-end line `[playcheck] late:` counts the in-betweens dropped for a GPU behind, how late presents were ready, and
how long handing one to the display took. `[host] build` names the build, the platform, the processor and the memory.

Three of the four player logs had no run-end lines at all: `Quit Game` in the overlay menu called `exit(0)`. It asks for
the quit a window close asks for now.

## Shown

Toy Story 2's first level on the Ally with a simulated display, a test-only change that kept each show's fence open until
the next refresh:

| | in-betweens dropped | presents to the window |
|---|---|---|
| fence of the last show (old) | 798 of 931 | 1,922 |
| fence of the last build (new) | 0 of 933 | 2,725 |

Without the simulated display the old rule dropped none, which is why no run here had shown it.

**Not shown** here: any real Windows driver. A player's PC showed it (below).

## A second player, on a 100 Hz screen

Report 229081 (Toy Story 2, Windows, RTX 3060 Ti, MAILBOX, `vsync=10.00ms`; the log has no `late:` line, so the build is
older than this fix). In 18 minutes 64,892 presents were planned and 50,773 intervals reached the window: about 14,100
pictures, 22%, were skipped, and the average was 46 a second. `records: in_betweens=30512` counts the pictures planned, not those shown.
A window that gives no image logs `sinkidle`; the log has none, so every skip was this rule's.

The fix does not change the other half: 60 pictures a second on a 100 Hz screen stand one or two refreshes each, in turn.
That is plan 0257.

**Confirmed on that PC:** the player installed Toy Story 2 v0.3.6, which has the fix, and reports that it runs great.
