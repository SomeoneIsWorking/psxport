---
id: 0245
title: The ports behave like PC games, saves first
status: in-progress
created: 2026-12-22
---

# 0245 — The ports behave like PC games, saves first

Asked for 2026-12-22 (Fedora PC), with C-12's autosave at save points: every port should have less memory card business
overall. A port has no card to insert, format, choose or fill up, so its screens should not talk about one.

## Design

Each title does this in its own menus, one screen at a time, through that screen's own guest transition. There is no
framework-wide hook over the card calls.

The measure for every screen the port adds or changes (user, 2026-12-22): a player should feel they are in a PC game, not
a PlayStation game on a PC. Where a console habit and a PC habit differ, take the PC one. The game's own look, world and
play stay as they are.

### Saves

- **Checks at boot and on entry** ("checking memory card", "do not remove"): not shown, when the answer is ready at once.
- **Choices with one answer** (slot 1 or 2, format this card?, create a save file?): answered for the player.
- **Save**: the game saves by itself where the title scope says so, with the autosave icon. A save the player asks for goes
  straight to the list of saves, or straight to saving where the game keeps only one.
- **Load**: "Continue" leads the title menu; loading by hand opens the list of saves.
- **The list of saves** reads like a PC game's: newest first, each with where it was made and when, autosaves marked. Slots,
  blocks and the card's 15-block limit are not the player's business. The autosave and its backups come from
  `CardAutosave::keptSaves()`.
- **Words that stay on screen** say "save" or "saved games" in place of "memory card", in the game's own lettering.
- **A real failure is still shown**, in words about the save: could not save, damaged save, no room left.

### The rest of the console

- Text that names console hardware ("controller port 1", "press START button", "turn off the power") says what a PC player
  does instead, with the key or button of the device in hand.
- The title menu and the pause menu can quit to the desktop, and settings are reached from the game's own menus
  (plan 0237).

What does not change: the saves themselves. The card file and its format stay as they are, existing saves load, a manual
save is never overwritten without the game's own confirmation, and a way to save by hand stays in every title that has one.

## Per title

First list each card screen and message the title can show, with how the player reaches it, then decide each by the rules
above. A title whose list is empty after its autosave work is done says so here.

| title | state |
|---|---|
| Tomba! 1/2, Vagrant Story, Spider-Man 1/2 | done (2026-12-22), in their v0.3.0 |
| Spyro 1/2/3, C-12, Toy Story 2 | done (2026-12-23), out with their next releases |
| Crash 1/2/3 | done (2026-12-23), out with their next release; every overwrite asks, which the original did not do |
| Mega Man X4 | done (2026-12-23), out with its next release; quitting from the title and pause menus is left |
| Crash Bash | done (2026-12-23), out with its next release; the autosave and Continue are left |
| CTR | done (2026-12-23), out with its next release; the cup question and quitting from the menus are left |
| Tekken 3 | done (2026-12-24, psx-tekken-3 plan 0039), out with its next release; it has no game in progress, so no Continue |

## Done when

In every title a player can start, save, continue and load without reading the words "memory card" or answering a question
about one, shown in the running port.
