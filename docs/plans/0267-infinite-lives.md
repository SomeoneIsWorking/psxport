---
id: 0267
title: Infinite lives in the games that count them
status: in-progress
created: 2026-12-23
---

# 0267 — Infinite lives in the games that count them

The user (2026-12-23), after asking for it in Mega Man X4 (psx-mega-man-x4 plan 0082): lives are useless in many games,
Crash and Spyro among them.

A setting in each game that has lives, off by default, under one shared name and wording. With it on a death takes no
life, so the player continues from the checkpoint and never sees a game over. Each game owns the change at the place
that takes the life.

- Asked for by name: Mega Man X4, Crash Bandicoot 1/2/3, Spyro 1/2/3.
- To check for lives: Toy Story 2, Tomba! 1 and 2, the rest of the workspace's titles.
- To decide per game: whether the counter is still shown, and what an extra life picked up is worth. In Crash the life
  crates still count towards a level's box total, so they stay.

## Progress (2026-12-23)

`psx::game::infiniteLivesSetting()` is the shared row ("Infinite lives", Off/On, off by default) and
`psx::game::SpareLife` the shared change around a routine. Done and seen in the running games, each with the count set to
0 and the player killed; with the setting off the same steps reach the game over in the games marked *:

| game | place |
|---|---|
| Mega Man X4 * | respawn `0x800200D4` |
| Spyro 1 *, 2 *, 3 * | the end of the death's fade: `0x8002C85C`, `0x80032E74`, `0x800498C0` |
| Crash 1 *, 2, 3 | the player's script, `crash::SpareLife` (Crash 3's game over was seen from an earlier attempt that left one life) |

The counter is still shown and keeps its number; extra lives picked up still count. Left: look for lives in Toy Story 2,
Tomba! 1 and 2 and the other titles.
