---
id: 0249
title: The press that closes the menu reached the game
status: resolved
symptom: closing the overlay menu with Circle also presses Circle in the screen under it
state_items: []
tags: [input, menu]
created: 2026-12-22
updated: 2026-12-22
---

# 0249 — The press that closes the menu reached the game

The overlay holds the pads and the keyboard while its menu is open. The Circle that closes it is still down on the
next poll, which is the game's again, so the game sees a new press: over Tomba! 2's pause menu it closed that too.

Fix: `HostInput::withholdMenuPresses` keeps every button that is down when the overlay lets go of the input from the
game until it is released.

Shown on the Ally (2026-12-22, hidden): Circle held through the close leaves Tomba! 2's pause menu open; the next press
of Circle closes it.
