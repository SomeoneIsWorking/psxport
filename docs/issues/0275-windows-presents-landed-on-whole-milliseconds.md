---
id: 0275
title: On Windows every present waited in whole milliseconds, so the frame rate looked uneven
status: resolved
symptom: on Windows the frame rate is unstable although the game keeps up; frame times swing by a millisecond or two
tags: windows,pacing,present
created: 2026-12-24
updated: 2026-12-24
---

# 0275 — On Windows every present waited in whole milliseconds

A player's report on RecompLauncher (227824, 2026-12-23): Tomba! Revamped v0.3.0 works, but its frame rate is very
unstable. Windows 11, Ryzen 7 5700X3D, RTX 3070, a 165 Hz screen.

## What the log shows

- The run is Tomba! 1, a 60 fps title, at 1920x1080 with the MAILBOX present mode. 2392 presents in 40.3 s, loads
  included: the game kept up.
- `[playcheck] presents: p50=17.00ms p99=18.25ms`, for a field of 16.72 ms.
- `vsync=6.06ms`: a 60 fps picture stays 2.75 refreshes of such a screen, so it is held three refreshes, and two every
  fourth time.

## Cause

`sleepUntilMs` (`runtime/psx/platform/host_clock.h`), the wait before every present, was `std::this_thread::sleep_for`.
The Windows C++ library makes that `Sleep`, which takes whole milliseconds, rounded up. Each present was late by its own
fraction of a millisecond or more. On a 165 Hz screen that also moves presents over a refresh edge, so the three-three-two
rhythm breaks at random.

## Fix

The wait is `SDL_DelayNS`: a high-resolution waitable timer on Windows 10 1803 and later, `nanosleep` elsewhere. The movie
player's wait is the same helper now.

Measured on Windows (GitHub's hosted Windows Server 2025, build 26100), three turns each of 600 waits of 16.7153 ms:

| | late p50 | late p99 | frame time p1 | p50 | p99 |
|---|---|---|---|---|---|
| before | 0.97-1.02 ms | 1.87-1.98 ms | 15.8-16.0 ms | 17.00 ms | 18.0 ms |
| after | 0.29-0.30 ms | 0.70-1.11 ms | 16.0-16.3 ms | 16.55-16.59 ms | 17.3-17.4 ms |

"Before" gives the player's own numbers, so this wait is what their log shows. What remains is the half-millisecond step of
Windows' high-resolution timer.

## The same player at 60 Hz

Their next log, Tomba! 2 with the screen at 60 Hz, has another cause: 0278.

## What stays

60 fps on a 165 Hz screen without variable refresh keeps the three-three-three-two rhythm. A 120 Hz mode shows each
picture twice; variable refresh removes it. In-betweens at the screen's own rate are plan 0257's subject.
