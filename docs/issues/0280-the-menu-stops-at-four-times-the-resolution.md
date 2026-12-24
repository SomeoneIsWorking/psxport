---
id: 0280
title: The menu's internal resolution stops at X4 although Auto draws at X8
status: resolved
symptom: the highest fixed picture size is X4, too low for a 4K screen; only Auto goes higher
state_items: S013
tags: menu,resolution
created: 2026-12-24
updated: 2026-12-24
---

# 0280 — The menu stops at X4

A player's report on Quiver (Crash, v0.2.1, Windows): the picture size option is too low at X4.

**Cause.** `kMaxIres` (`runtime/psx/game/mods.cpp`) and the row's names (`mod_row_model.cpp`) ended at 4. Auto takes the
number of PSX pictures the screen's height holds, 8 or 9 at 4K, up to the memory cap.

**Fix.** The row goes to X8. The memory cap (`iresCap`) still holds a size the device cannot take.
