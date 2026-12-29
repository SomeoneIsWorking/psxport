---
id: "0314"
title: "A launcher starts one title of a collection directly"
status: in-progress
created: 2026-12-29
updated: 2026-12-29
---

Asked for by the user on 2026-12-29: openSU shows each game of a collection as an entry of its own, and picking it starts that game without the
selector.

`--title <slug or serial>` (`ProductHost::runNamed`, `docs/title-host.md`). openSU took the same words as its convention for every port. The selector still comes
when the player returns to it from the game. A title without a disc asks for its own disc.

Seen on 2026-12-29: `--title spyro2` boots Spyro 2 with no selector before it.

Left: a declaration a launcher can read without starting the program, that a release takes `--title` and which names it holds. openSU proposes its form.
Known limit: a program that updates itself starts again without the argument, so that one start shows the selector.
