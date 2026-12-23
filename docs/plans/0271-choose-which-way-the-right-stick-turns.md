---
id: 0271
title: The player chooses which way the right stick turns the camera
status: done
created: 2026-12-23
---

# The player chooses which way the right stick turns the camera

The user asked for this on 2026-12-23 (Fedora), and says it had been asked for before; no earlier record exists. Most of
these games turn the camera with the shoulder buttons in the inverted sense, and the right stick was given the same sense.

## Settings

- "Invert camera left/right" and "Invert camera up/down", saved, in the settings menu of every title whose camera the
  right stick turns. Up/down is shown only where the stick tilts the camera.
- Off: stick right looks right and stick up looks up, as the mouse does. On reverses that axis. Default off. The default
  is not the user's words; it changes the direction where the stick is inverted today, so the release notes name it.
- The mouse gets the same pair of its own, "Invert mouse left/right" and "Invert mouse up/down", off by default, shown
  where the mouse turns the camera. It has only Invert Mouse Y today (0241), whose saved value is kept.
- Neither pair changes what L2/R2 do.
- First-person look by the right stick (Vagrant Story) follows the same two settings: it is the same stick
  and the same question. C-12's visor aims with the left stick and keeps the game's sense.

## L2/R2

Where the right stick turns the camera, L2/R2 may be given to something more useful in that game (the user, 2026-12-23).
It is allowed, not required: chosen title by title, and left alone where nothing fits better. They are freed only while the
right-stick camera is on, so a pad or keyboard without a right stick can still turn the camera. Button hints and the README
change with them. The settings above do not wait for this.

## Where it lives

`runtime/psx/input/camera_stick.*`, beside the mouse look: the two settings and the signed reading a title's camera takes
(`Pad::cameraStick()`, + right and + up; `cameraLookFrom` for C-12, whose guest reads the stick itself). A title declares
its axes with `GameRuntime::cameraStickAxes` and never asks about inversion. The rows are on the Mods tab, above the mouse's.

## Titles

| title | camera | before |
|---|---|---|
| Toy Story 2 | turn | right looked right (as L2); unchanged |
| C-12 | turn, tilt | right looked left; now right |
| Spyro 1/2/3 | turn, tilt | right looked left, and so did the mouse; both now right |
| Vagrant Story | turn, tilt, first-person look | right looked right; unchanged |

Others (Tomba, Crash, Crash Bash, CTR, Spider-Man, Mega Man X4, Tekken 3) have no right-stick camera of ours.
Spider-Man's own analog controls are still to be checked.

## Proof

Each title in both positions of each setting: the camera angle read before and after a held stick, and pictures.

Done 2026-12-23, hidden, 1920x1080, with an injected stick and mouse, in all six games and in Vagrant Story's first-person
look. Angle steps (4096 to a turn) for right then left, or up then down:

| game | stick turn, off | on | stick tilt, off | on |
|---|---|---|---|---|
| Toy Story 2 | +567 / -576 | -567 / +608 | | |
| C-12 | +697 / -780 | -650 / +616 | +299 / -501 | -462 / +468 |
| Spyro 1 | +286 / -226 | -210 / +207 | -264 / +160 | +58 / -273 |
| Spyro 2 | -424 / +357 | +357 / -392 | -192 / +602 (held 1 s) | +105 / -261 |
| Spyro 3 | -392 / +357 | +357 / -392 | -538 / +348 (held 1 s) | +105 / -261 |
| Vagrant Story | +600 / -600 | -600 / +600 | +315 / -315 | 0 (at its limit) / +315 |

In the pictures right looks right and up looks up with every setting off. 200 mouse counts turn each camera about 200 steps,
reversed by the mouse's own pair. A row switched in the menu was written to the settings file (Vagrant Story).
Not checked: a real pad or mouse in a shown window.

L2/R2 keep their retail job in every title: nothing clearly better was found, and no title was studied for it.
