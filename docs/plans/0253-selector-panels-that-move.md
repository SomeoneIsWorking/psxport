---
id: 0253
title: Selector panels that move, and a notice for missing discs
status: done
created: 2026-12-22
---

# Selector panels that move, and a notice for missing discs

The user (2026-12-22): a still picture suits Tomba, but not every game has one (Spyro 1 has only its wordmark), so
other games need moving panels; a game whose disc is missing can leave the selector if a warning names it. Splitting
the products into one per game was floated and is not wanted for now.

## Decision

Each title gives what suits it. A title with a painted picture (Tomba! 1 and 2, Spider-Man 1 and 2) keeps a still. A
title whose title screen is a scene (Spyro 1/2/3, Crash 1/2/3) shows that screen running live from the player's disc:
Spyro sits under the logo, with no "press start". Left alone it goes on into its own attract demo.

- **A quick path in each port, no saved machine.** The user (2026-12-22) chose this over a machine saved on first use:
  the title boots behind its plain picture and goes straight to its scene, unpaced and undrawn, the way its debug warp
  reaches a level: every logo and hold ends as a press ends it, and Spyro 2 and 3 move their scene's own frame from cue
  to cue to the part it loops, where only Spyro is left. What remains is the game's own loading.
- **Why not movies.** Of the ten games in multi-title products only Spider-Man 1/2 and Tomba! 2 carry any; the
  Spyro `.STR` files are speech streams and the Crash discs hold none.
- **All at once, from the first frame.** The user (2026-12-23) found a wait on such old games wrong and wanted every
  panel to appear together. Each scene leaves a picture on the player's PC, and the next time those stand in the panels
  from the selector's first frame while the scenes come up behind them. The very first time the pictures come together:
  on the Ally 1.7 s after the selector opens for Spyro (about 700 of the games' own frames) and 7 s for Crash (about
  2300, most of them its logos landing and Crash 3's camera moving in).
- One scene is shown running at a time. A panel left waits where it was.

## Owners

- `GameRuntime::panelScene()`, `panelSceneShowing(Core &)`, `panelSceneButtons(...)`: a title takes part, its title screen
  is up, what it presses on the way.
- `Game::reachingScene`: on the way there. `Game::nobodyPlays`: the title leaves its "press start" out.
- `PickerPanels`: the pictures and the scenes, each a `TitleSession` with a `PanelRun`: no player input, a memory card of
  its own, every present handed to the selector (`RenderState::presentToHost`).
- `PickerPanes`: a scene covers its panel at any scale, smoothed.
- Spyro: `Warp::hurryTitleScene`, `FieldOwner::takePresentationSkip`. Crash: `Runtime::panelSceneButtons`.

## Missing discs

A title whose disc cannot be opened has no panel, even when its executable was extracted before. The band names the
titles left out.
