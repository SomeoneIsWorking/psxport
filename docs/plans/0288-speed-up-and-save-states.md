---
id: 0288
title: Speeding the game up, and save states, for the player
status: planned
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

- An action of the key map (0282), "Speed up", in every game, held; a setting makes it a switch instead. Key and button can be changed.
- Tab, as asked, where the game leaves it free; C-12's inventory is on it. On a controller a stick press only where the game does not use it.
- Twice, three times or four times the speed, or as fast as the PC can. The sound plays faster at a fixed rate or is muted. No in-betweens while it runs.
- Timed things (races, countdowns) speed up with the game, since it is the game's own clock that runs faster.

## Save states

- "Save State" and "Load State" as actions, F5 and F9, and as rows on the Game page, with a few numbered places that show a picture and the time.
- They live apart from the game's own saves and autosaves and never replace them. Loading one asks nothing, so the state from just before the
  load is kept as a way back.
- A state belongs to one build and one disc: after an update an old state may be refused. The menu says so in words, and points to the game's saves.
- First each game has to pass: a state saved on every kind of screen resumes there. Known not to: Toy Story 2's front end
  (psx-toy-story-2 0076). Where a screen cannot be saved, the row says so.
- Loading while a card write or a load is under way waits for its end.

## Order

1. Speed, in all games. 2. States in play, game by game. 3. The page with pictures.
