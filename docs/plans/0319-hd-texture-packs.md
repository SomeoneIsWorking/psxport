---
id: 0319
title: HD texture packs made for emulators, with help to set them up
status: planned
created: 2026-12-29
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
- Not documented by either: the hash functions; for DuckStation also the names of page textures and of whole background pictures.
  Beetle PSX HW is GPL: read for facts, nothing copied. DuckStation's source forbids derived work (CC BY-NC-ND): take the facts from its
  documentation and from dumps of a known picture, whose hash can be found by trying the common functions.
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

Done when a DuckStation pack and a Beetle PSX HW pack each show in Vagrant Story from a folder dropped on the window. The player who asked
is answered on GitHub when that version is out.
