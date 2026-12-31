---
id: 342
title: One over-the-shoulder view for every shooter mode
status: done
state_items: []
tags: [camera, input, user-request]
created: 2026-12-31
---

# One over-the-shoulder view for every shooter mode

C-12 plays as a third-person shooter (psx-c12 plan 0009), and Toy Story 2 does while a button is held (psx-toy-story-2 plan
0079). What both need is here, once.

- `runtime/psx/shoulder/`: the view's angles and axes, the right stick and the mouse as one look (`ShoulderLook`), the
  camera behind the right shoulder that a title's own ray pulls in before a wall (`ShoulderRig`), and a crosshair for a game
  that has none in the middle (`drawCrosshair`).
- `GuestCalls` in `runtime/cpu/guest_call.h`: registers and stack kept around calls made from inside a guest function.
- `TouchButton::action`: a touch button that holds an action of the title's own, as a key does.

A title keeps when the mode is on, how its character walks and poses, and what a shot does.
