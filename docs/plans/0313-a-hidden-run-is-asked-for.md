---
id: 0313
title: A player's start always opens a window; a hidden run is asked for
status: in-progress
created: 2026-12-28
updated: 2026-12-29
---

# 0313: A hidden run is asked for

The user wants this as the proper fix behind issue 0312 (2026-12-28), in every port it applies to and not only the PS1 ones.
Pull request 70 closed the reported case first; the user asked for this one on 2026-12-29.

## Before

`Config::fromEnvironment` showed a window only when it recognised a package. Any start it does not recognise becomes the
hidden tool run: 120 steps, no message, exit code 0. A launcher sees success and the player sees nothing.

## Design

- With nothing asked for, the product opens its window, wherever it was started from.
- A hidden run happens only when the caller asks for it by name, and every maintainer tool and test does.
- Files missing at a player's start: a message on the screen and a non-zero exit code, never a silent end.
- Finding the package decides where assets and data are, not whether there is a window.

## Steps

1. List the tools, tests and CI jobs that rely on the hidden default, and have each ask for it.
2. Turn the default round in `config.cpp` and its callers (`show_window`, `run_budget`, `product_host`).
3. A test that starts the product from an unpacked folder, a linked folder, a wrong `APPDIR` and none.
4. The other ports: check each for a hidden run that a player's start can fall into, and record it in that port.

## Progress

- 2026-12-29, steps 1 and 2: `PSXPORT_SHOW_WINDOW` is on unless the caller sets 0. Every tool that starts a product goes
  through `agent_environment`, which already asks for the hidden run; no CI job starts one. The package only names the assets
  and the data folder (issue 0312). A failed start already shows a message when a window is wanted (`failure_notice`).
- Left: the other ports (step 4), which belong to their own repositories.
