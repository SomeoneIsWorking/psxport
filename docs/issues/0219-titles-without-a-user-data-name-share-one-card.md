---
id: 0219
title: Titles without a user-data name share one card
status: resolved
created: 2026-12-06
updated: 2026-12-22
---

# 0219 — Titles without a user-data name share one card

Since `906d839a` (psx-tomba issue 0118) a title's card is `card.mcr` in its user-data folder,
`Game::userDataDirectory()`. A title that declares no `HostIdentity::userDataName` falls back to `psxport`, so Spyro,
Crash, Crash Bash, CTR, Vagrant Story, Tekken 3, Spider-Man and C-12 all open `~/.config/psxport/card.mcr`. That is
one shared memory card across those titles, and they also share one bug-report folder.

Fixed in `1fb80e71` (2026-12-18): `Game::userDataName()` falls back to the title's catalog slug, so every title has its
own folder, and `CardAutosave::adoptShared` copies its first card from the shared one. Only the title selector still
uses `psxport`.

As filed: each title should name its own folder: its existing `~/.config/<slug>_port` settings folder or a plain name, declared
once. Then the fallback can go.

On 2026-12-06 the operator copied CTR's old player card (`psx-crash-team-racing/scratch/saves/card.mcr`, with
`BASCUS-94426-SLOTS`) to `~/.config/psxport/card.mcr`, and Mega Man X4's (`megamanx4.mcr`) to
`~/.config/megamanx4/card.mcr`. No other title had a player card in `scratch/saves/`.
