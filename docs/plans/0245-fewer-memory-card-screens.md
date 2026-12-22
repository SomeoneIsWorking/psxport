---
id: 0245
title: Players see saves, not memory cards
status: planned
created: 2026-12-22
---

# 0245 — Players see saves, not memory cards

Asked for 2026-12-22 (Fedora PC), with C-12's autosave at save points: every port should have less memory card business
overall. A port has no card to insert, format, choose or fill up, so its screens should not talk about one.

## Design

Each title does this in its own menus, one screen at a time, through that screen's own guest transition. There is no
framework-wide hook over the card calls.

- **Checks at boot and on entry** ("checking memory card", "do not remove"): not shown, when the answer is ready at once.
- **Choices with one answer** (slot 1 or 2, format this card?, create a save file?): answered for the player.
- **Save**: the game saves by itself where the title scope says so, with the autosave icon. A save the player asks for goes
  straight to the list of saves, or straight to saving where the game keeps only one.
- **Load**: "Continue" leads the title menu; loading by hand opens the list of saves.
- **Words that stay on screen** say "save" or "saved games" in place of "memory card", in the game's own lettering.
- **A real failure is still shown**, in words about the save: could not save, damaged save, no room left.

What does not change: the saves themselves. The card file and its format stay as they are, existing saves load, a manual
save is never overwritten without the game's own confirmation, and a way to save by hand stays in every title that has one.

## Per title

First list each card screen and message the title can show, with how the player reaches it, then decide each by the rules
above. A title whose list is empty after its autosave work is done says so here.

| title | state |
|---|---|
| C-12 | in-level save points first (psx-c12), then the rest |
| Spyro 1/2/3, Crash 1/2/3, Toy Story 2, Tomba! 1/2, Spider-Man 1/2, Vagrant Story, Mega Man X4 | to list |
| Crash Bash, CTR, Tekken 3 | to list; no autosave goal recorded yet |

## Done when

In every title a player can start, save, continue and load without reading the words "memory card" or answering a question
about one, shown in the running port.
