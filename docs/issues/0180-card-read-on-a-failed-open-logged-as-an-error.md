---
id: 0180
title: Card read on a failed open logged as an error
status: resolved
created: 2026-10-27
updated: 2026-12-05
---

# 0180 — Card read on a failed open logged as an error

Status: closed (2026-10-27). Owner: `runtime/psx/platform/memcard.cpp` (`file_read`).

## Observed
Tekken 3 logs `[card:error] read on fd -1 which is not an open card file — returning -1` at boot on a fresh card.

## Cause
With `PSXPORT_DEBUG=card`: `open 'bu00:BASLUS-00402TEKKEN-3' mode=1 -> FAIL`, then B0:0x34 read and B0:0x36 close on
the returned fd -1. The guest reads its save without checking the open, and the BIOS answers -1 for a bad descriptor,
which is what `file_read` returns. The error level and the comment claiming no guest reaches this path were wrong.

## Fix
The bad-descriptor read logs at debug level; the comment states the case. The bad-descriptor write stays an error:
no title has been seen writing after a failed open, so one there is still a defect to trace (an open of ours that
failed wrongly would land there too).

## Proof
`psx-tekken-3/scratch/player-bugs/card2`: the same open/read/close sequence, no error line.

All-title real-time run on psxport `79dcd0e6` (40 s paced, hidden, `scratch/player-bugs/realtime_all.py`, load 4.8-10.9): 0 error lines in all 11 titles; Spyro, Crash, X4 and Tekken 3 0 missed, CTR, Tomba, Spider-Man, Vagrant and Crash Bash at most 0.19%, Toy Story 2 0.74% (its boot hold, issue 0057), C-12 12.5% (psx-c12 issue 0006).
