---
id: 0217
title: Menu rows answer A differently
status: resolved
created: 2026-12-02
updated: 2026-12-05
---

# 0217 — Menu rows answer A differently

User, 2026-12-02, Ally, Tomba! 2 (report `20261202-141422`): in RmlUi some settings toggle on A and others
enter a toggle mode on A, which is inconsistent.

Expected: A does the same kind of thing on every row.

## Cause and fix

Whether A flips a row or starts editing it followed the row's binding, not its values: every Mods row cycled on A
(Aspect and Resolution too), while every title setting and debug parameter entered edit mode (two-value ones too).
Fix `ef91e031`: `RowBinding::steps_with_arrows` now answers from `values()` for every binding: two values flip on A, more take A to
edit with Left/Right, as openSU's toggles and choices do. Mods rows step both ways (`ModRowModel::step`).
