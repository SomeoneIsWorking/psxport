---
id: 0292
title: What titles had to work around for their controls, menus and quick saves
status: open
symptom: a title replaces or links framework parts itself, or a row or state lacks something the player needs
state_items: []
tags: [api, controls, menu, touch]
created: 2026-12-24
updated: 2026-12-24
---

# 0292: What titles had to work around for their controls, menus and quick saves

Collected from the titles' work on plans 0281, 0282 and 0288. Each is small and stands alone.

**The player can meet it**

- Spyro 1-3 share one settings file: a key changed in one game can collide with another game's default.
- The sides of a read-back picture are not in a saved state, so Spyro 1 refuses a quick save on its pause screen.
- "Load older quick save" with none there closes the menu without a word.
- `revealMenuRow` can put the focus on a hidden row.
- A 2D title cannot hide "Smooth shapes" and "Steady edges", which do nothing there.
- Key rows, and mouse and stick rows in a title's own settings, have no help text.
- Debug rows show an arrow sign that a title's own font may lack.

**Only the titles meet it**

- Asking whether the touch controls show needs `touch_pad.h`, which needs touch-ui.
- `HostPackets::moveX` moves a draw area only as far as the picture's edge.
- No touch or key layout that follows the character or the situation, and no `mouseLook()` per moment.
- No touch button whose hold and drag picks a move.
- `Pad::actionDown` ids are not in `.pad` recordings.
- No action rows owned by a title.
