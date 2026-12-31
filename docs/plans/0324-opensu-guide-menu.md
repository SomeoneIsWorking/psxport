---
id: 0324
title: The port answers openSU's Guide menu
status: planned
created: 2026-12-29
---

# 0324 — The port answers openSU's Guide menu

openSU has a port SDK (contract version 1, socket named by `OPENSU_PORT_SOCKET`; the opensu repo's `sdk/port/README.md` and the example
beside it). psxport is its first real port. The Guide menu then shows, over the game and on its page: Save state, Load state, Undo load, and
the port's own options.

- One psxport owner speaks the contract, for every title: quick save and load through the existing state owner, options from the same
  list the port's menu shows. Undo load needs the state from just before a load kept.
- Suspend game: `suspend` and `resume` come with `shared/game-suspend` (plan 0338).
- Option ids there hold only letters, digits, `.`, `_` and `-`.
- Known gaps on their side: options show only after the port's first start; Flatpak and streamed ports do not get it yet.
- Check: `tools.port_check` in the opensu repo. What is wrong or missing in the contract goes back to the opensu agent before others follow it.

Comes after the user's open defect reports.
