---
id: 0317
title: Gyro aim
status: planned
created: 2026-12-29
---

# 0317: Gyro aim

The user, 2026-12-29: aiming by moving the controller. Recorded; not started.

## What the player gets

- While a game is in one of its aiming views, turning the controller moves the aim on top of the stick, for the fine part of it.
- An option: off, while aiming, always; with its own sensitivity and an inverted up and down. A button to hold still while the
  controller is brought back to rest.
- Any controller with a gyro (DualSense, DualShock 4, Switch controllers, Steam Deck, ROG Ally) and a phone or tablet itself.

## Where it fits

- C-12: the aiming visor now, and the shooter mode (psx-c12 plan 0009) most of all.
- Toy Story 2: the first-person view, and the held aim of its shooter mode (psx-toy-story-2 plan 0079).
- To read before anything is promised: the first-person views of Spyro and Spider-Man. The other games have nothing to aim.

## Design

- psxport reads the sensor once for every game and turns it into view movement in the same units as mouse look, so a game that
  already takes the mouse gets it with no code of its own; the game only says when it is aiming.
- Zelda 3D Revamped has a gyro aim being worked on: compare with it, and share the code if it is the same job.
- Drift: the resting rate is measured while the controller lies still.
