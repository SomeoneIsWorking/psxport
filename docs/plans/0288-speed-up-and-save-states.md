---
id: 0288
title: Speeding the game up, and save states, for the player
status: in-progress
created: 2026-12-24
---

# 0288: Speeding the game up, and save states

Asked by a player on GitHub (psx-toy-story-2 report 7, 2026-12-24): a key that makes the game run faster, Tab for example, and a way to save and
load a state, on the thumbstick presses for a controller. The user finds it reasonable. For every game, in psxport.

## What is there

- `Game::fastForwarding` already runs a game without pacing: the pacer does not sleep, a movie does not wait, the sound is dropped
  (`frame_pacer.cpp`, `native_fmv.cpp`, `spu_audio.cpp`). Only replays, warps and title scenes use it.
- `MachineState` saves and restores a whole game; the debug channel and bug reports use it.

## Speed

Done 2026-12-24 (`psx::frame::GameSpeed`), in every game:

- An action of the key map (0282), "Speed Up": Tab, or the key left of 1 in the games that use Tab. No controller button by default, since a
  stick is easily pressed in play; the player can set one. Held, or on and off by a setting.
- Two, three (the default) or four times the speed. No in-betweens and no sound meanwhile. Movies keep their speed, and the menu too.
- Measured in C-12 at real pace: 120 game frames in 4 s, 359 at three times, 479 at four.
- Timed things (races, countdowns) speed up with the game, since it is the game's own clock that runs faster.

## Quick save

In psxport 2026-12-24 (`psx::state::QuickSave`), on per title through `GameRuntime::quickSaves`:

- "Quick Save" and "Quick Load" are actions of the key map, F5 and F9, and rows of the menu, as in PC games. No controller button by default.
- The newest and the one before it are kept beside the memory card, and the moment before a load, which "Undo Quick Load" goes back to.
- They are apart from the game's saves: a load leaves the memory card as it is. A save or load waits while a card file is open.
- A state that is refused leaves the game where it was, and a short notice says why. Older states keep loading as `MachineState` promises.
- `GameRuntime::quickSaveReady` answers no on a screen whose native state is not in a state; `quickLoadReady` may still answer yes there, so a
  quick save loads from the title. Such a load has no undo.
- Numbered places with pictures are not planned: two quick saves and the undo do the same with less to manage.

| title | state |
|---|---|
| C-12 | on: seen in a briefing, in play, from another mission, from a fresh start, and undone |
| Toy Story 2 | on in levels, and loads from the title (psx-toy-story-2 0091) |
| Crash 1/2/3 | on (psx-crash 0070) |
| Spider-Man 1/2 | on (psx-spider-man 0065) |
| Spyro 1/2/3 | on, and load from the title; Spyro 1 refuses a save on its pause, inventory and dragon screens (0292) |
| Vagrant Story | on, over the pause menu too, and loads from the title; not tried in a fight or a scene |
| Tomba! 1/2 | on, over the pause menu too, and load from the title (psx-tomba 0180); not tried in a boss fight |
| CTR, Mega Man X4, Crash Bash, Tekken 3 | on; Tekken 3 ended once on a quick save at its title (psx-tekken-3 0041) |

## The game stands still behind the menu

A menu the player opens with Esc in play now stops the game (`psx::frame::MenuPause`); it ran on behind it. Each changed setting lets a
few steps pass so the picture shows it. A menu opened from the game's own title or pause screen is not held, since the game waits there itself.
