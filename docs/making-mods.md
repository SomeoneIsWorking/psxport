# Making a mod

A mod is a folder, or a .zip of it, that a player adds in the port's menu under Mods, or puts into the mods folder that page opens. It works with
the player's own disc as it is: nobody has to change theirs, and the disc file is never written.

A mod holds only what its author made. It must not hold files of the game.

## mod.json

Every mod has one, at the top of its folder:

```json
{
  "name": "Pig Latin",
  "version": "1.0",
  "authors": ["A. Author"],
  "about": "The pigs speak properly at last.",
  "credits": "Letters by B. Artist.",
  "game": "SCUS_944.54",
  "needs": "0.5.0"
}
```

`name` and `game` are required. `game` is the serial of the game, or a list of them. `needs` is the oldest version of the port the mod works with. The
Mods page shows the name, version, authors, `about` and `credits`.

## Pictures

Put pictures anywhere in the folder, named as DuckStation names its texture dumps (`texupload-...png`) or as Beetle PSX HW does. A larger picture is a
sharper one. They are used while the mod is on, whatever the HD textures setting says, and change while the game runs.

## Texts

`texts.json` gives new texts by the original ones:

```json
{
  "port": { "Drop out Charles": "Send Charles off", "Continue": "Go on" },
  "game": { "MAIN.EXE": { "Quit game": "Stop here" } }
}
```

- `port`: words the port draws in the game's own menus. They may have any length that fits the screen.
- `game`: the game's own texts, by the file of the disc they are in. The original has to be the whole text. The new one has to fit in its place: as many
  letters as the original, and up to three more where the game left room. The Mods page and the log name each text that was left out.

A letter is one byte of the game's font. `"\u0005"` writes the byte 5, for games and changed code that give such bytes a meaning.

## Letters

`letters.json` changes what the letters look like and which there are:

```json
{
  "font": "letters.ttf",
  "words": "title.ttf",
  "cells": { "`": "é", "~": "ñ" }
}
```

- `font`: a TrueType or OpenType font in the mod, for the game's texts. It needs a capital H, by which its size is set.
- `"font": "disc"`: the letters as they are on the disc (or as the mod changes them there), not the port's smooth ones.
- `words`: the font of large lettering, such as a title menu's.
- `cells`: a letter the game's font has, and the new one drawn in its place. `texts.json` may then use the new letter as such. Tomba! 2 draws `l`, `*` and `\`
  as other signs, so leave those three alone.

## Voices

`voices/<name>.wav` plays in place of a clip the game streams from its disc: speech, and in some games music. Any .wav will do; it is heard for as long as the
clip it replaces, so a longer one is cut off.

To learn the names, make a folder `heard` in the mods folder (the Mods page opens it) and play: every clip that starts is written there as `<name>.wav`. Words
may follow the name: `voices/1a2b3c4d charles greets.wav`. Take the `heard` folder away when done; what is in it is the game's and must not go into a mod.

A clip has the same name on every disc that has the same recording. The sound of movies and short sound effects cannot be replaced this way.

## Changes made on a disc

Many mods begin as a changed copy of the game: a translation with new voices, for example. The port makes a mod of such a copy:

```
tomba2_port --make-mod original.chd changed.chd my-mod
```

It compares the two discs file by file and writes what is new to `my-mod/disc`, and a `mod.json` to fill in. Both discs may be .chd, .cue or .bin. Code, texts,
pictures, sounds and voices all come along. Only new bytes are written; what stayed the same or only moved inside its file is named by its place, so
nothing of the original goes into the mod. The first disc has to be the original the port plays.

- A file may become longer. Files that are new on the changed disc are left out, and the command says so.
- These changes fit only the disc they were made from. On another version of the game the mod is refused with a line that says so.
- A file that was packed anew, such as a compressed archive, comes out nearly whole. Change such a file by its pictures or texts where possible.
- Where a changed function of the game has a port version of its own, the game's changed one is used, without the port's improvements to it.

Tomba! 2 takes such mods, and mods with texts in `game`. The other games take pictures, voices, `port` texts and letters.

## Values

`values` in `mod.json` sets numbers a game lets mods set. Tomba! 2 has:

| name | usual | what it is |
|---|---|---|
| `sign_scale` | 1 | the size of the letters on signs, 0.5 to 2 |
| `clear_sign_scale` | 1 | the same for the sign of a finished event |
| `event_line_shift` | -8 | where the second line of an event's message starts |

## Trying it

Pictures, voices, `port` texts, letters and values change as the mod is turned on or off. A mod with changes to the disc or with `game` texts counts from the next start of
the game; the Mods page has a row for that. Where two mods change the same thing, the one that comes first on that page wins. Two mods that change the same bytes of
the disc cannot both be on.

A quick save made with such a mod loads only with that mod on. The game's own saves are not tied to mods.
