---
id: 0198
title: Restructure leftovers
status: open
created: 2026-11-10
updated: 2026-12-05
---

# 0198 — Restructure leftovers

Status: open. Owner: `config/` (registry), `cpu/gte_beetle.cpp` (GTE globals), `.clang-tidy`.

The October restructure plan is finished except these items; the plan itself is retired.

- `bugprone-easily-swappable-parameters` findings are not fixed.
- The config registry is accessors over the CVar ladder, not one immutable `Config` reached through `Game`;
  hot paths cache knobs in function-local statics.
- `ProjParams::sCurrent` and Beetle's `GTE_BindState`/`GTE_CurState` are process globals.

## Session transcripts (2026-12-05)
Transcripts: the 2026-11-10 restructure close-out moved these items here; no later session reports any of them done.
