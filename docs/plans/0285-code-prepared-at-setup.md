---
id: 0285
title: Code prepared at setup, on the player's device
status: planned
created: 2026-12-24
---

# 0285: Code prepared at setup

Decided by the user on 2026-12-24 for every port on a recompiler. The first written plan is x86port's
`docs/plans/0003-prepared-code.md`; this one holds what is particular to PS1. Nothing is built before the measurement below, and
the controls (0282) and the options in the games' menus (0281) come first.

## What

At setup, on the player's device and from their own disc, psxport's own recompiler translates the code on a list that the port
ships, optimises the hot part more, and keeps the result between starts. The list comes from our own play and holds addresses,
counts and facts, never code or bytes of the game. The run-time recompiler stays for everything not on the list, and the
interpreter as its reference.

## What is particular to PS1

- **Code loaded over other code.** An address alone names nothing: an entry is the loaded image's identity and the address, the
  key native overrides already have (`runtime/cpu/image_identity.*`). The images can be read from the disc at setup, without
  playing.
- **Invalidation.** Prepared code is dropped through the one invalidation owner, as a block translated in play is. Code the game
  changes in memory after loading does not match its image, so it goes to the run-time recompiler.
- **When the kept result is void:** another version of the port, another disc image, another processor.

## Measure first

How long the new recompiler takes for one level's code at a load, in a small test without a game run. 0159 and 0174 measured 40 to
70 ms, with Lightrec and mostly on still pictures; the new recompiler was never measured. If it takes a few milliseconds, this plan says
so and the step stays small for PS1.

## Rules it changes

G001's non-goal no longer names a kept translation (2026-12-24). `AGENTS.md` still says that translation is never saved and that no
install path makes one, and `docs/migration.md` follows it; they are reworded when the step is built.
