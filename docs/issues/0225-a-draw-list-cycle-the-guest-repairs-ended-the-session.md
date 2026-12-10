---
id: 0225
title: A draw-list cycle the guest repairs two frames later ended the session
status: resolved
created: 2026-12-10
---

# 0225 — A draw-list cycle the guest repairs two frames later ended the session

## Observed

Tekken 3 closed with "The game asked to draw a list that never ends" right after a round was won
(psx-tekken-3 issue 0033). Every VS KO reproduced it 146 fields later, at 4:3 and at 16:9.

## Cause

Retail Tekken 3 builds the cycle itself on its round-reset frame: it draws each fighter's prelinked shadow template
twice into one buffer, and the second draw links the template's first packet to the first draw's head. On a console
DMA2 runs alongside the CPU, so the GPU loops on the shadows until the game rebuilds that buffer two frames later and
rewrites the first link. The game goes on. Issue 0192 made every revisit fatal on the premise that a console never
leaves such a list. That holds only for a cycle the guest never repairs (Mega Man X4 issue 0043, which recurred every
frame).

## Fix

`OrderingTableCursor` stops at a revisit and reports it (`DrawListCycle`). `submitOrderingTable` asks
`DrawListCycles` (on `Core`) whether the same table's previous walk ended at a revisit too. If so, the console
would hang: `refuseDrawListCycle` latches the fault as before. Otherwise one `[gpu:warn]` line names the node, the
table, the field and the writer, and the walk ends with what it drew. Title chain walks (`PacketChainWalker`,
Spyro's bins) still refuse their first revisit. Debug walks of a table no longer latch the fault.

## Shown

psx-tekken-3 issue 0033.
