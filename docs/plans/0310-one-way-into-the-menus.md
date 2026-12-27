---
id: 0310
title: One way into the menus, and keys chosen for what the player does
status: in-progress
created: 2026-12-26
---

# 0310: One way into the menus, and keys chosen for what the player does

Three in-game reports of the user's from Toy Story 2 (2026-12-26, desktop PC, v0.3.10). They count for every title.

1. A bug report cannot be filed while the port's menu is open. It should be possible there and show the menu as it was.
2. Speeding the game up stands three times in Controls: two settings at the top and the key near the end. The settings should be a page of
   their own under Gameplay; the key may stay in Controls.
3. Escape opens the port's menu with the saves, and P the game's pause menu, whose options open the port's menu again. Two ways into menus that
   overlap are disliked.
4. The key that skips a cutscene was hard to find, and the user still did not know it afterwards; Enter was expected. It was P, seemingly
   because P pauses and pause is the pad's Start. Keys are chosen for what the player does, never carried over from the pad's button.

## Design

- **One way in.** Esc skips, else pauses the game with its own pause menu, else goes back one step, and opens the port's menu only
  where the game has none of these: `docs/ui-architecture.md`, The one way out. Every title's pause menu has an OPTIONS row that opens the port's
  menu, where the saves and Quit game are. The controller's menu button and the touch screen's do the same.
- **Skipping** is Esc, Enter, Space, and A, B or Start on a controller, with the key named in the corner as a movie begins.
- **Default keys** follow what the player does. The I, J, K, L diamond and Right Shift, which stood for the pad's face buttons and Select, go
  where a better key does the same; a title with a mouse keeps J as the attack for play without one. P stays a second pause key. Keys a
  player has set stay as set.
- **Game speed** is a page under Gameplay in every title's menu; the key's row is in Controls.
- **A bug report** can be filed over the open menu, which stays on the picture and is there again afterwards.
- **Crash 1** (user, 2026-12-27): Esc opening the port's menu there is accepted, provided it skips every cutscene as elsewhere.

## Progress

- Done in psxport and Toy Story 2 (2026-12-26): all of the above, seen in runs from the user's reported state and from boot.
- Every other title but Vagrant Story (2026-12-27), each seen in a hidden run: Esc in play, on the pause menu's rows and at the title, and one
  skipped card or movie. Three answers are not the plain ones: Crash 1's pause has no menu, so Esc opens the port's menu there; Crash Bash's
  rules go back a page, and open the port's menu on the first; the other player's pause in Tekken 3 opens the port's menu. At a screen that
  takes Start alone Confirm presses it too (`GameRuntime::waitsForStart`, Spider-Man's PRESS START).
- 2026-12-27: `skipButton`, for a scene that leaves on another button than Start; Crash 1, 2 and 3 leave every film, demo and
  talking head on any skip key (psx-crash issue 0084 names what cannot be left). Spyro 1's Options row opens the port's
  menu, and Spider-Man 2 pauses and goes on with Esc, both seen in play.

## Left

- **Vagrant Story**: psx-vagrant-story plan 0074 has the steps.
- **A player's own keys under the new defaults**, not tried. Start from a settings file of the last release whose `keys` line
  (`input/key_map.*`, "action:code,code ...") has changed keys, and see each kept. `KeyMap::rebuild` takes the saved actions as they are and
  gives an action the file lacks its new default, without asking whether a saved action already has that key: two actions on one key is the
  case to look for. New or renamed ids since the releases: Crash Bash `jump`, Crash 1 `c1_spin_2`, C-12 `second_attack`.
- **A report with typed text over the open menu**, not tried. Reports are only ever written to the local folder; run with settings and folder of the
  run's own (`agent_environment`).
- Not tried either: touch and a real controller, a recording with Esc replayed, each new default key pressed in play, the Game speed page anywhere
  but in Toy Story 2, the other player's pause in Tekken 3.
