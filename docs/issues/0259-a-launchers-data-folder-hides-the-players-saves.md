---
id: "0259"
title: A launcher's own data folder hides the saves the player already has
status: resolved
symptom: started by RecompLauncher or Quiver, a game the player has saves for shows none
state_items: []
tags: [saves, release]
created: 2026-12-22
updated: 2026-12-22
---

Each title's `recomplauncher.json` points `PSXPORT_USER_DATA` at the launcher's data folder, so the game looked for its
card only there and began with an empty one. The saves in the usual folder were untouched but not shown. For a player of
v0.2.1 they are in the shared `psxport` folder, which nothing looked at either.

Fix: a title with no card in the launcher's folder starts from a copy of the usual folder's card and autosave copies
(`CardAutosave::adoptEarlier`, `docs/config.md`). The copy runs only where
there is neither a card nor an autosave, and the card takes its name last, so one cut short runs again whole. Settings are
not copied.

Shown 2026-12-22: the packaged Tekken 3 with no, own, shared, both, newer and cut-short cards. Tomba! 2: the autosave on
the card came across and Continue loaded it, but none of its three `.sav` copies did, as its save files are named
`BASCUSP94454...` and the copy looked for `SCUS94454`. The copy now looks for the number alone. This also held for copies
moved from the shared folder since `1fb80e71`. Run again: all three copies are equal, the usual folder is untouched, and
Continue loads the newest autosave.
