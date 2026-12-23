---
id: 0264
title: A save of several blocks lost its blocks to the next save
status: resolved
created: 2026-12-23
---

# 0264 — A save of several blocks lost its blocks to the next save

Found 2026-12-23 while checking the saves on the Ally: the card there holds a Vagrant Story save of three blocks, a Spyro 1
entry whose block holds Vagrant Story's data, and Tomba! 1 entries that hold nothing (those are issue 0228's).

Cause: `Memcard::dirCreate` took one directory entry whatever the file's size and left it without a next block, while reads and
writes ran on into the blocks that follow it. The next file created took one of those blocks, and each of the two then
wrote over the other. Vagrant Story saves three blocks, so its second save damaged the first. In v0.3.0 the
damaged save still reads "Game loaded." No other title's save on the cards seen takes more than one block.
All releases up to v0.3.0 have it.

Fix: a file takes as many entries as its size needs, linked as the BIOS links them; reads and writes follow the links; a create
fails when too few blocks are free; an erase frees them all. A transfer past a file's last block fails.

A card from an older port is repaired when it is opened (`Memcard::adoptFileChains`), after a copy is kept beside it as
`<card>.before-repair.mcr`:

- a file whose first block no longer starts with a title frame, inside the reach of a longer file before it, is removed;
- a longer file gets the blocks after it that are its own, and spare blocks for those another file has taken, so
  nothing can write over that file again. What was overwritten is lost.

Seen 2026-12-23 in Vagrant Story, hidden, on copies of the Ally's card: the old save is repaired with its three blocks unchanged
and loads into the game; a second save, and that save made again, leave the first's blocks as they were, and the second
loads. The same steps in v0.3.0 put the second save on the first one's third block. A card with two saves from v0.3.0
opens with the second whole and the first separated from it.
Not tried: a full card.
