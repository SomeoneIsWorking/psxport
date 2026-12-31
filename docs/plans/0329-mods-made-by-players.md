---
id: 0329
title: Mods made by players, and a kit to make them with
status: planned
created: 2026-12-30
---

# 0329: Mods made by players

The user on 2026-12-30: some mod support with an SDK, so that people can put into the games what they want.

## What there is

Texture packs from a folder or a .zip (0319), models and textures as visual mods (0204), and the ports' own play mods in the options.

## Design to work out

- A mod is a folder or a .zip in the game's mods folder with a small manifest: name, version, author, the game it is for, its options. The
  menu lists the mods, turns each on and off while the game runs, and shows its options as rows like the port's own.
- Code: a script language in a sandbox (Lua is the likely one), not native libraries: one mod then runs on every platform and cannot reach
  the player's files or network. It hears events (a frame, a level start, a hit, a button action) and calls named functions of the game.
- Names, not addresses: each title gives its mods an API made from its decomp's symbol map (player, camera, objects, moves, items), so a
  mod does not break when the port changes. Raw memory reads and writes stay possible, marked as such.
- Assets: textures, models, sounds and texts replaced or added by name. Nothing of the original games is ever in a mod kit; a mod that
  needs something from a disc reads it from the player's own.
- The kit: a template mod, reload while the game runs, a console with the mod's errors, the API's pages made from the same names, and
  two or three example mods that are really useful.
- A quick save, a bug report and a replay name the mods that were on. A mod that fails is turned off with its error shown; it never ends
  the game.

## First step

One title and one real mod end to end. Spider-Man is the candidate: an Enter Electro move in the first game (psx-spider-man 0084) written as
a mod would show whether the API is enough.

## A second real case: a translation

The Arabic translation of Tomba! 2 (psx-tomba 0197) is to be a mod, by the user's word on 2026-12-31. It needs what the design above does
not have yet: a mod that names a patched executable the port accepts beside the original (by SHA-256), turns off named text drawers of the
port so the patched game draws its own, replaces the port's own strings by name, and brings a font. A quick save names the disc it was made on.

## Decided on 2026-12-31

- Mod support comes next, with the Arabic translation of Tomba! 2 (psx-tomba 0197) as the first real mod.
- A mod works with any player's disc: nobody patches theirs, the disc file is never changed, and the mod brings everything it needs, voices
  included. A patched disc is only what an author may start from: a tool compares it with the original on the author's machine and writes the
  mod from the differences (text, letters, pictures, sounds and voices, changed code), checked by hash, never whole original files.
- To settle: a disc of another region or revision. Text, letters, pictures and voices named by what they replace can work on all of them;
  differences in code fit only the build they were made from.
