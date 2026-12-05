---
id: 0216
title: The menu needs a button besides Guide
status: resolved
created: 2026-12-02
updated: 2026-12-05
---

# 0216 — The menu needs a button besides Guide

User, 2026-12-02, ROG Ally (relayed by the Painted Wall agent): "since my guide button doesn't work, I can't open
psxport RmlUi ... I think psxport needs another button for its menu, maybe start + select or R3+L3".

Under Painted Wall the game reads a virtual pad that carries Guide only through Painted Wall's Guide + Y pass-through
(Start + Select stands in for Guide there: alone it opens Painted Wall's menu, with Y it passes Guide to the game), and the Ally's own Guide sometimes stops answering until a reboot.
psxport toggles its menu on Guide or Esc alone (`runtime/ui/rmlui_overlay.cpp` `RmlOverlay::event`).

Fixed 2026-12-02 (`5479e9af`): L3 + R3 together toggle the menu as Guide does (`RmlOverlay::event`, `isMenuPress`). Not
Start + Select: Painted Wall takes it for its own menu, and PSX titles read it (reset combos). Shown in Tomba 2 through the virtual Xbox pad: L3 alone leaves the game, L3 then R3 opens the menu, R3
then L3 closes it.
