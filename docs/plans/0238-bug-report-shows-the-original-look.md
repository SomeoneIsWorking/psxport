---
id: 0238
title: The bug report shows the original look beside the screen
status: planned
created: 2026-12-22
---

# 0238 — The bug report shows the original look beside the screen

Tomba! 2 report `20261220-210305` (Fedora): the report form's second picture should show what the PlayStation would
draw, for example the game's own fire next to better fire, preferably the GTE picture if that is not too hard.

`psx.png` (`runtime/psx/debug/bug_report_session.cpp`) is the guest draw area from the device VRAM, so a mod's own
packets are in it. It should be the frame drawn with the title's enhancements off, from the same state, at the
frame of `screen.png`.
