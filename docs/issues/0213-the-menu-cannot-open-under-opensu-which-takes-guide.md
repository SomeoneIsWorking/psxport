# 0213 — The menu cannot open while openSU is in front: openSU takes Guide

Status: open (reported 2026-12-01, Ally, relayed by the openSU agent). Owner: the passthrough is openSU's
(`docs/issues/godot-and-psx-ports-no-controller.md` there); psxport's side is `runtime/ui/rmlui_overlay.cpp`
`RmlOverlay::event`.

## Reported
Launched from openSU on the Ally, the ports get no controller, and openSU keeps Guide for its own menu. The user
asked that the PSX agent be told, since psxport also opens RmlUi with Guide, and suggested a Guide passthrough
chord such as Guide + Y.

## Contract
psxport's menu toggles on the pad's Guide button or the Esc key, nothing else. openSU passes a Guide press through
to the game on a chord it owns (Guide + Y proposed); the game sees an ordinary Guide press.
