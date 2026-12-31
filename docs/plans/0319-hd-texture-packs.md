---
id: 0319
title: HD texture packs made for emulators, with help to set them up
status: in-progress
created: 2026-12-29
updated: 2026-12-30
---

# 0319: HD texture packs

The user, 2026-12-29: players must be able to use their HD textures in every title, and the port has to help them set these up. It
came from a player of Vagrant Story (psx-vagrant-story GitHub issue 1), who saw "Visual Packs" in the menu and could not find where the
textures go. Vagrant Story is the pilot.

Order: after the drafts of 2026-12-28, the Tomba! 2 and Toy Story 2 defects and C-12's two items.

## What is there (plan 0204)

`TextureReplacements` draws an image in place of a VRAM upload, found by the hash of the upload's pixels: palette-aware, right with
partly overwritten uploads and in the in-betweens, kept in states. `VisualPack` reads psxport's own `pack.json`. Missing: the emulators'
own formats, art for a part of a page put together from several uploads, streaming (all art sits in one atlas), and any help.

## Formats

- **DuckStation.** `textures/<serial>/replacements/`, one file per texture, for example
  `texupload-P4-<index hash>-<palette hash>-64x256-0-192-64x64-P0-14.png` (also `.jpg`, `.webp`): mode, hash of the indices, hash of the
  palette, size of the upload, offset in it, size of the part, and the palette entries hashed. Direct-colour names have no palette
  fields. `config.yaml` holds aliases and rules that change matching: reduced palette range, copies counted as writes, splits and
  joined uploads. This is close to what psxport tracks already. (Its wiki, page "Texture Replacement".)
- **Beetle PSX HW** (RetroArch). `<disc file name>-texture-replacements/`, PNG files named as its dump names them. Most packs are of
  this kind. Its documentation does not give the naming.
- **What the names hold** (found 2026-12-29). DuckStation, from its dumps of `testprog/guest/textures.c`, whose texels are known:
  `texupload-[ST]<P4|P8|C16>-<texels>-<palette>-<upload w>x<h>-<x>-<y>-<part w>x<h>-P<first>-<last>`. Both hashes are XXH3 (64 bits, seed
  0): of the whole upload's pixels, and of the palette's entries `first` to `last`. The upload's size is in halfwords, the part's place and size
  in texels. `ST` marks draws that blend; there a half-clear pixel is one that blends. `texpage-` hashes the part of the page and
  `vram-write-` ends in the XXH3 of the upload. All nine hashes of the test program were computed and are equal
  (`tools/testprog/texture_names.py`). Its source was not read.
  Beetle PSX HW, from its own source as vendored: `<texels>-<palette>.png`, the zlib CRC-32 of the whole upload's pixels and of the whole
  palette, 0 for direct colour. Its picture covers the whole upload.
- A Vagrant Story pack of its own kind: VS Reimagined's allows no other port without its maker's written permission. The port neither
  names nor detects it.

## Phases

1. **Test program.** `tools/testprog` gets a scene with known textures: 4-bit, 8-bit and direct, two palettes on one picture, an animated
   upload, an upload in parts, a picture copied inside VRAM. Dump it in both emulators; the names give the hashes.
2. **Reading.** One pack reader per format turns a folder into the same list of art for `TextureReplacements`. Lookup is by hash when an upload
   lands, never per draw.
3. **Weak devices.** Images are decoded off the frame, uploaded as they are first needed, compressed where the GPU can, and dropped when a
   budget is reached; until an image is ready the original shows. The whole pack is never in memory.
4. **Setup in the port.** The "Visual Packs" row becomes "HD textures":
   - Choose a folder or a `.zip`, or drop it on the window. It is used where it lies.
   - The port says what it found: the format, the game and version it is for, the number of images, and after a moment of play how many
     matched. When none do it says why: another region, another game, an unknown format, or an archive it cannot read.
   - On and off at once, in play. Several packs, the first one wins.
   - A button that opens the folder. With no pack chosen the row says so, instead of a switch that does nothing.
   - On Android the system's own picker gives the folder.
5. **Vagrant Story**, then the other titles by looking, since the reader is the framework's.

No pack is shipped or downloaded, and none is linked unless its maker offers it openly.

## What is built (2026-12-29)

`TexturePack` reads both formats from a folder or a `.zip`; `PackArt` finds an upload's images by hash when it lands, has a worker decode an
image when a draw first needs it, and drops the longest unused when the atlas (it grows to 8192x8192, 4096 on Android) is full. A draw whose
picture comes from several uploads or parts is put together; where a pack has no image the game's own texel shows. The menu page "HD textures"
is made from a title's `visual_packs` row, so every title has it. Several packs, the first one wins; a pack in `<user data>/hd-textures` is found
by itself. `tex packs` and `tex drop <path>` for agents.

Not built:
- DuckStation's `texpage-` and `vram-write-` names (the menu counts them as not supported) and the rules in `config.yaml` other than `Aliases`.
- `.webp`, `.dds`, `.7z` and `.rar`. The menu says so for the archives.
- Textures compressed for the GPU, and smaller copies for far away surfaces.
- The picture is still 15-bit: an image's colours are dithered to it.
- Android picks a `.zip` only, which is copied into the game's folder; an app cannot read a folder of the player's.

Seen 2026-12-30 in Vagrant Story, in the prologue's hall with test packs made for this (the game's own pictures, tinted and lined, four
times the size): a DuckStation pack as a folder and as a `.zip`, each dropped on the window; a Beetle PSX HW pack as a folder; a pack found in
the textures folder; the switch off; and psxport's own art (plan 0204) beside it. Tomba! 2 without a pack is as before. The Beetle PSX HW names were
computed from its source's rules, not taken from a dump it made. A repeated tile is named by its first draw, which may leave out the tile's first
row; the image's own first row stands for it.

Next: a real pack of each kind, played for longer; then the other titles by looking.

Done when a DuckStation pack and a Beetle PSX HW pack each show in Vagrant Story from a folder dropped on the window. The player who asked
is answered on GitHub when that version is out.

Released with Vagrant Story v0.5.0 on 2026-12-30; the player is answered and wants to try a full pack.

2026-12-31: a Spyro player read the option as asking for a file and did not know which. The row's help says what kind of pack is meant and that
none comes with the port.
