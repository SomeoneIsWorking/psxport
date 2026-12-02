# 0216 — The menu needs a button besides Guide

User, 2026-12-02, ROG Ally (relayed by the Painted Wall agent): "since my guide button doesn't work, I can't open
psxport RmlUi ... I think psxport needs another button for its menu, maybe start + select or R3+L3".

Under Painted Wall the game reads a virtual pad that carries Guide only through Painted Wall's Guide + Y pass-through
(Start + Select stands in for Guide there), and the Ally's own Guide sometimes stops answering until a reboot.
psxport toggles its menu on Guide or Esc alone (`runtime/ui/rmlui_overlay.cpp` `RmlOverlay::event`).
