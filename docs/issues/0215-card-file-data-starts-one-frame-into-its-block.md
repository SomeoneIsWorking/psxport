---
id: 0215
title: Card file data starts one frame into its block
status: resolved
created: 2026-12-02
updated: 2026-12-10
---

# 0215 — Card file data starts one frame into its block

Found 2026-12-02 while fixing psx-mega-man-x4 issue 0049.

Observed: `memcard.cpp` `mc_data_frame` puts a file's byte 0 at frame `block * 64 + 1`, and `dirCreate` records
63 frames per block. On a PSX card a file's data is all 64 frames of its block, byte 0 (the "SC" title frame) at
frame `block * 64`.

Effect:
- A file that fills its block (Mega Man X4 writes 0x2000 bytes to its one-block file) puts its last frame in the
  next block's frame 0; in block 15 that frame is past the card and the write fails.
- A card image from a console or another emulator reads one frame off in every file.

Proper fix: data at `block * 64 + off / 128`, size 0x2000 per block. Every card image the port has written through
the file API (Tomba 2, Spyro and others, on Fedora and the Ally, plus the cards inside bug reports) holds its files
one frame later, so the change comes with a one-time conversion of those images: in each used block, move frames
1..63 to 0..62.

## Session transcripts (2026-12-05)
Transcripts: recorded 2026-12-02 while fixing psx-mega-man-x4 0049, "recorded but not fixed"; `mc_data_frame` still adds one frame at HEAD.

## Fix (2026-12-10)

Tomba! 1's Load page (psx-tomba `titles/tomba1/docs/issues/0013`) counts a file's blocks as `(size + 0x1FFF) >> 13`
from its DIRENTRY (DSPSUB2 `0x800E795C`), so a 63-frame size of 8064 bytes was 0 blocks and the save was never listed.

`Memcard::dataFrame` puts byte `off` at frame `block * 64 + off / 128`, and a created file records 0x2000 bytes a
block (`Memcard::kBlockBytes`); `CardAutosave` reads a new file through the same placement. `Memcard::adoptFileLayout`
converts an image in the old layout when the card opens and after a save state restores its card: a used entry whose
size is a multiple of 8064 and not of 8192 has its frames moved down one and its size rewritten to blocks * 0x2000
(`[card] block N: moved a K-block file to its block's first frame`). Autosave copies hold file bytes, so they need no
conversion.

Shown on Tomba! 1 (`psx-tomba/scratch/t1fix/`): an old-layout card from the report's replay converts and its save
lists and loads ("01 Lv.1 ... Ol' Pond", into the field); a save made on the fixed build lists and loads the same.

Still open: a file of more than one block takes one directory entry and runs on into the next blocks, which stay
marked free; the BIOS links one entry per block (0x51, 0x52.., 0x53).
