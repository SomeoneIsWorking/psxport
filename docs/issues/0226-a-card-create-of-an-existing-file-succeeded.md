---
id: 0226
title: A card create of an existing file succeeded
status: resolved
created: 2026-12-10
---

# 0226 — A card create of an existing file succeeded

User, 2026-12-10, on the Ally: Tomba! 1's Save page shows "Save Error!" over three "New block." slots
(psx-tomba `titles/tomba1/docs/issues/0013`).

Cause: `file_open` (`runtime/psx/platform/memcard.cpp`) answered B0:0x32 with the create bit (0x200) by opening the
file when the name was already on the card. The BIOS refuses that create with "file already exists" (0x11, the
B(54h) error list). Tomba! 1's save (DSPSUB2 `0x800E7B98`, three tries) creates with `0x10200`; a create that
succeeds is closed and the loop tries again, and only a create that fails goes on to `open(name, 2)` and `write`.
With every create succeeding the game never wrote, left an empty one-block file per try, and reported the error.

Fix: a create of a name the card holds returns -1. Card log of the report's pad replay
(`psx-tomba/scratch/t1fix/`): before, `open 'bu00:BASCUS-94236TOMBA-00' mode=10200 -> fd=3` three times and no
write; after, create, `-> FAIL, the file exists`, `open mode=2`, `write len=3072 -> IOEND`. The page then listed the file as 0 blocks, issue 0215.
