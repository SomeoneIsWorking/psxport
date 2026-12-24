---
id: 0281
title: Every game's own Options entry opens one list with the PC options and the game's settings
status: done
created: 2026-12-24
---

# 0281: The game's Options hold the PC options

Asked for on 2026-12-24: what Tomba! 2 has (psx-tomba plan 0078, "One Options screen") goes into the other games.
Today a player looks for resolution or 60 fps in the game's Options, finds only the 1990s settings, and has to know
the key that opens the port's menu.

## The form is chosen per game

Decided by the user on 2026-12-24: the port's menu opened from Options, or rows added to the game's own option pages,
whichever suits the game. What counts either way: Options leads to the PC options and the game's settings, and a setting
has one home. The steps below describe the first form.

The port's plain grey menu with tabs does not ship any more (user, 2026-12-24, looking at Toy Story 2's): every game gets a menu in its own look
before its next release.

## What a title does

1. Its own Options entry, on the title menu and in the pause menu, opens the port's menu over the screen it was
   chosen on (`rml_overlay.setVisible(true)`; psx-tomba `GameMenus::openOptions`). Closing it returns there. The
   screen behind waits: no attract timer runs and no press reaches it. A game with no Options entry gets one where
   its menu is drawn by the port, or in the pause menu.
2. The game's own settings (volumes, speakers, message speed, button layout and the like) are rows of that menu,
   grouped by kind in the title's `assets/menu/menu.rml`. The settings file owns them and the guest's option block
   follows (psx-tomba `game/ui/game_options.*`), through the game's own apply routine, so loading a save does not
   bring old volumes back.
3. Rows that do nothing on a PC are left out and named in the title's plan: screen position, and vibration while the
   port drives no motor. What only the game can show (a button-mapping screen, a sound test) stays the game's, one
   row away.
4. The menu is drawn in the game's own look, as Tomba! 2's is: colours, frame, a freely licensed font near the
   game's. No picture from a disc is committed.
5. A setting has one home. Port rows a title added to its own pages before this move to the menu.
6. A title with its own `menu.rml` carries the update rows too (`docs/updates.md`, "Turning a title on", step 2).

## Titles

| title | state |
|---|---|
| Tomba! 2 | done (psx-tomba 0078) |
| Spyro 1/2/3 | done (psx-spyro 55feab0) |
| Vagrant Story | done (psx-vagrant-story 0770883) |
| Crash 1/2/3 | done (psx-crash 0066) |
| Crash Team Racing | done |
| Mega Man X4 | done (psx-mega-man-x4 0086) |
| C-12 | done (psx-c12 0010) |
| Toy Story 2 | done (psx-toy-story-2 0089) |
| Spider-Man 1/2 | done (psx-spider-man 0064) |
| Tomba! 1 | done (psx-tomba 0173) |
| Crash Bash | done (psx-crash-bash 0056) |
| Tekken 3 | done (psx-tekken-3 0042) |
