---
id: 0248
title: A thumb slides between d-pad directions, and the pinned Android build pieces
status: in-progress
created: 2026-12-22
---

# 0248 — A thumb slides between d-pad directions, and the pinned Android build pieces

Two shared submodules moved; psxport takes both in one change:

- `vendor/touch-ui` to 879ce8f: a finger on the touch d-pad steers without lifting. The sink now gets one action bit a
  call; `TouchPad`'s sink sets and clears bits, so it needs no change.
- `vendor/target-platform` to afcf325 or later: android-port is pinned. It also moves the desktop SDL pin, so every title
  rebuilds its dependencies once: take it when the Ally's queue is short.

## Done when

Both pins are on main, Tomba! 2 builds and plays from them on Linux, and a slide on the touch d-pad turns Tomba.

setup-ui `f6d3e6d` (2026-12-22), after the releases that follow v0.2.1: the setup screen shows in red why a file was
refused, a dropped file counts as chosen, and choosing again after a refusal starts over. No call has to change; a dropped
file reaches `FirstRunSetup` only through the session's status and its validator.

## Progress

- 2026-12-23: touch-ui 879ce8f, setup-ui ec189df and target-platform 376b622 are taken. Tomba! 2 and Tekken 3 build and run
  from them on Linux, and Tekken 3's Windows program, built by cpp-build, plays under Wine. Not tried: the slide on a
  touch d-pad, and the setup screen's new refusals.
- 2026-12-25: target-platform 4f5a65c (android-port a4ed10a with SDL fork f33563f25, one Android prefix for all projects). Dependency builds
  now get `ANDROID_PORT_NDK`, which android-port's toolchain file needs. Tekken 3 builds and runs from it on Linux. Not tried: a Windows
  package and an Android build. Keep the unstripped `libmain.so` of each Android release; crashes are resolved with it.
