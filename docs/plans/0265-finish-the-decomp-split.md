---
id: 0265
title: Finish the decomp split, and take guest addresses from the decomps at build time
status: planned
created: 2026-12-23
updated: 2026-12-23
---
# Finish the decomp split

Asked for 2026-12-23, ahead of new port features on the titles named here; bug fixes players need still come first. The
rules are the `decomp-split` skill's; the overview over all projects is `DECOMP-SPLIT.md` in the user records.

| Step | What | State |
|---|---|---|
| 1 | Mega Man X4: a fork of `sozud/mmx4` (AGPL-3.0 stays on the fork, none of its code enters the MIT port) takes the notes (`docs/re-frontier.md`, `re-player-object.md`, `references.md`, 509 lines) and is pinned in its place; about 298 hand-written addresses | waits for the player-report work in that repo to land |
| 2 | Crash Bash: a fork of `jake-r-r-w/crash_bash_decomp` (MIT) takes `docs/re-frontier.md` (190 lines) and is pinned; about 70 addresses | not started |
| 3 | Tomba: the 811-line list in `docs/guest-addresses.md` goes to the symbol maps of the decomps it belongs to | not started |
| 4 | Addresses generated from the pinned decomps at build time, title by title, C-12 or Vagrant Story first | not started |

Prior art is searched again before each fork. No new generator is written: x86port's `tools/symbol_constants.py` reads splat
`symbol_addrs` files, the format these decomps use. If it fits PS1 titles, overlays included, it moves to a shared home
that x86port takes it from too, settled first with the xmen2 and lf2 agents; lf2 may be adding structure sizes and field
offsets, so ask before changing it.
