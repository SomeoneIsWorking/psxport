---
id: 0231
title: Vagrant Story crashed on the missing card rename
status: resolved
created: 2026-12-15
---

# 0231 — Vagrant Story crashed on the missing card rename

User, 2026-12-15: a game crashed on the Ally and they did not recall which. The Ally's crash report `20261212-075412-crash` (Vagrant Story) ends
`unimplemented BIOS B0:0x44` and `vs_main_execTitle tail stopped at 0x000000B0`: the title called the BIOS
`rename(old, new)` (a0 `0x8010AA40`, a1 `0x8010AA60`, from `0x8010412C`) and the HLE had no entry for it, so the
call was a fault and the run aborted.

Fix: `file_rename` (`runtime/psx/platform/memcard.cpp`) answers B0:0x44. It returns 1 and rewrites the directory
frame's name (0x0A..0x1F) when `old` is on the card, `new` is not, and `new` fits the 20-character name; else 0, as
the BIOS does.
