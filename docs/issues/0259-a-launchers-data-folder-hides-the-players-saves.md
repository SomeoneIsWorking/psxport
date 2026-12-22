---
id: "0259"
title: A launcher's own data folder hides the saves the player already has
status: investigating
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

To be shown with a packaged build before the next release.
