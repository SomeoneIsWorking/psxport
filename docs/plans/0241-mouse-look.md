---
id: 0241
title: Mouse look for every title with a right-stick camera
status: in-progress
created: 2026-12-22
updated: 2026-12-22
---

# 0241 — Mouse look for every title with a right-stick camera

Vagrant Story report 20261218-214156: a title whose camera the right stick turns should turn it with the mouse too.
Titles: Vagrant Story (psx-vagrant-story plan 0066), Spyro 1/2/3 and C-12.

## Framework

- `GameRuntime::mouseLook()` (default false): the title's camera reads the mouse. It is separate from
  `hostOwnsRightStick()`, because C-12's guest reads the stick from its own pad words.
- `Pad::mouseLook()`: the motion of this pad frame in counts, after sensitivity and inversion, +x right, +y down. It is a
  distance: a stick deflection is a held speed that saturates, and Spyro's vertical stick is an absolute tilt.
  `psx::input::MouseTurn` makes whole angle steps of it and keeps the fraction.
- It is zero while a pad replay feeds the guest or another Game holds the player's input. A `.pad` recording does not
  carry it, so a replay of a session turned by the mouse has the camera elsewhere.
- `HostInput::followMouseLook` owns the hold. The window takes the mouse (`RenderWindow::followMouseCapture`, SDL
  relative mode) while the Game holding the player's input serves pad frames and its menu is closed, and only when
  shown and focused. The menu, a pause, a movie, a lost focus and the hand-over to another title let it go and drop the
  motion not taken. An unmapped window never takes the mouse; `mouse move` on the control channel reaches it.
- Settings: Mouse Look (default on), Mouse Sensitivity (25-400%), Invert Mouse Up/Down and Left/Right (plan 0271), added to the Mods tab of a title
  whose `mouseLook()` is true.

Mouse buttons press nothing: binding them to pad buttons is left out.

## Shown working

Vagrant Story, hidden, with injected motion (2026-12-22): 42 moves of 1 to 12 counts turned the camera by exactly the
counts sent; both axes, 50% sensitivity and inversion scale and flip them; nothing turns while the menu is open or the
setting is off. The three rows show and step in the menu. Taking a real mouse in a shown window has not been run.

A paused frame drops motion, so `step` on the control channel never shows any: test in `play`.

## Left

Spyro's and C-12's cameras.
