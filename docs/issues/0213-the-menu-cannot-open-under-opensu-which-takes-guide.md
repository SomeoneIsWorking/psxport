---
id: 0213
title: The menu cannot open while openSU is in front: openSU takes Guide
status: resolved
created: 2026-12-01
updated: 2026-12-05
---

# 0213 — The menu cannot open while openSU is in front: openSU takes Guide

Status: fixed 2026-12-01 in openSU 37df583b, shown on the Ally in Spyro (Guide + Y, Settings › Guide chords, sends a plain Guide press to the
game's virtual pad) and 1a4a04a5 (that pad is the port's only pad, in slot 0). Owner: openSU
(`docs/issues/godot-and-psx-ports-no-controller.md` there); psxport's side is `runtime/ui/rmlui_overlay.cpp`
`RmlOverlay::event`.

## Reported
Launched from openSU on the Ally, the ports get no controller, and openSU keeps Guide for its own menu. The user:
"you should also get in contact with the PSX agent because it also uses guide keys to show RmlUi, I don't know how
it can be solved, maybe we can add a guide passthrough chord like Guide + Y?"

## Contract
psxport's menu toggles on the pad's Guide button or the Esc key, nothing else. openSU passes a Guide press through
to the game on a chord it owns (Guide + Y proposed); the game sees an ordinary Guide press.
