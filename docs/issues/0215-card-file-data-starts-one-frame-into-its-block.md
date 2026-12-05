---
id: 0215
title: Card file data starts one frame into its block
status: open
created: 2026-12-02
updated: 2026-12-05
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
