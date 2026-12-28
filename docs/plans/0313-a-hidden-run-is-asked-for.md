---
id: 0313
title: A player's start always opens a window; a hidden run is asked for
status: planned
created: 2026-12-28
updated: 2026-12-28
---

# 0313: A hidden run is asked for

The user wants this as the proper fix behind issue 0312 (2026-12-28), in every port it applies to and not only the PS1 ones.
Not started: the user has no token budget for it now. Pull request 70 closes the reported case until then.

## Today

`Config::fromEnvironment` shows a window only when it recognises a package. Any start it does not recognise becomes the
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
