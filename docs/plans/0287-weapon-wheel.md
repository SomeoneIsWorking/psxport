---
id: 0287
title: A weapon wheel for games with several weapons, for controller play
status: planned
created: 2026-12-24
---

# 0287: A weapon wheel for controller play

The user, 2026-12-24, after seeing C-12's new controls (0282): games where the player carries several weapons could get a weapon wheel
for controller use. Recorded; not started.

## Why

On a keyboard a number picks a weapon at once. On a controller C-12 still steps through them with one button, as the original does.

## What it could be

- Holding the weapon button opens a ring of the weapons carried; the right stick points at one and letting go takes it. A short press
  still takes the next weapon.
- psxport draws the ring and reads the stick once for every game. The game names its weapons, their pictures from its own art, which are
  carried and which is in hand, and puts the choice in hand through its own function.
- C-12 has the last part: `WeaponChoice` picks a carried weapon by number through `Weapon_Select`.
- Touch could open the same ring from its weapon button.

## To settle for each game

- Which games: C-12 first. Tomba! 2's weapons, Vagrant Story's and Mega Man X4's are to be read before anything is promised for them.
- Whether time stops, slows or runs on while the ring is open. The game's own pause menus and their rules decide what is fair.
- Which button is free where the weapon button is already held for something else.
