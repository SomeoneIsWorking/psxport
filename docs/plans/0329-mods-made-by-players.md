---
id: 0329
title: Mods made by players, and a kit to make them with
status: in-progress
created: 2026-12-30
---

# 0329: Mods made by players

The user on 2026-12-30: some mod support with an SDK, so that people can put into the games what they want.

## What there is

Texture packs from a folder or a .zip (0319), models and textures as visual mods (0204), and the ports' own play mods in the options.

## Design

**A mod** is a folder or a .zip in `<user data>/mods` with a `mod.json`: name, version, authors, credits, about, the game (serial or slug), the
port version it needs. `docs/making-mods.md` is the page for its author. It works with any player's disc: nobody patches theirs, the
disc file is never written, and the mod brings everything it needs.

**Step 1 brings data, by the name of what it replaces where there is one:**

- pictures, by the texture packs' names (0319), whatever the HD textures setting;
- the port's own texts and the game's texts, by the original text, so they fit another region or revision that has the same text;
- letters: a font, new letters in the cells of the game's font, or the disc's own letters in place of the port's outlines;
- voices and other sound streamed from the disc, a .wav by the clip's name: the CRC-32 of its first three sectors with sound, so it fits any disc
  with the same recording. `mods::VoiceClips` puts it in as the clip's sectors are decoded, for as long as the clip lasts;
- values a title lets mods set (Tomba! 2: the size of signs, the place of an event's second line), applied before projection;
- changes to files of the disc (code, sounds, voices, anything without a name): new bytes only, by file and sector. What only moved in a file is
  named by its place in the original. Each changed sector names the CRC-32 of the original it was made from, so another revision is refused.

`<product> --make-mod <original disc> <changed disc> <folder>` writes those changes. A changed disc is only one way to begin.

**On the disc.** `Disc::setLayer` lays the changes over the image as sectors are read, sounds included. A file that grew lies past the end of
the disc and its directory record says so, for the guest's file search and the port's. The port still judges the player's own executable by
SHA-256 before any change goes in.

**The port's native code.** A native stands in for one guest function. When a loaded image is bound, `mods::ChangedCode` finds the function's
extent in the original and leaves the native out if a mod changed a byte in it; the changed guest code runs, and every other native
stays. Only a title that does this takes disc changes (`GameRuntime::takesDiscMods`, Tomba! 2 first). Not covered: a native that holds a copy of
guest data, or that calls another native directly; Tomba! 2's text drawers ask.

**The menu's Mods page** turns each mod on and off, chooses which comes first, adds a .zip and opens the folder. The first of the list wins. Pictures,
voices, texts of the port, letters and values change at once. A mod with changes to the disc or to the game's texts counts whole from the next start of the
game, and the page has a row for that; two such mods that change the same bytes cannot both be on.

**A broken mod** is refused with one line on that page (no mod.json, another game, another revision, damaged, a letter with no place); it never ends
the game. A text too long for its place keeps the original, and the page says which.

**Saves.** A quick save names the mods whose disc changes are in it, and loads only with the same ones, saying which it needs. Memory card saves
are not tied to mods. A bug report names the mods that are on.

**Code is a later step, as a script in a sandbox (Lua is the likely one), not as native libraries.** Mods come from strangers. A native library can
do whatever the player's account can, needs a build for each system and does not exist on some; a script sees only what it is handed, runs the
same everywhere, and can be stopped when it fails or hangs. It would hear events (a frame, a level start, a hit, a button) and call named functions
of the game from the decomp's symbol map, and have no files and no network. Changed guest code in a disc change is not that risk: it runs inside the
emulated console and reaches only its memory.

**Later, allowed by this design:** voices from a player's own Japanese disc (psx-tomba 0185) as a layer made on the player's machine by the same
comparison; files that are not on the disc; voices longer than the clip they replace.

## First mod with code

One title and one real mod end to end. Spider-Man is the candidate: an Enter Electro move in the first game (psx-spider-man 0084) written as
a mod would show whether the API is enough.

## Decided on 2026-12-31

- Mod support comes next, with the Arabic translation of Tomba! 2 (psx-tomba 0197) as the first real mod.
- A mod works with any player's disc: nobody patches theirs, the disc file is never changed, and the mod brings everything it needs, voices
  included. A patched disc is only what an author may start from: a tool compares it with the original on the author's machine and writes the
  mod from the differences (text, letters, pictures, sounds and voices, changed code), checked by hash, never whole original files.
- Text, letters and pictures are named by what they replace, so they can fit other regions and revisions. Differences in code fit only the build
  they were made from.
