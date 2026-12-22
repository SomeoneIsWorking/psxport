---
id: 0244
title: Every title reads a .bin/.cue disc image as well as a CHD
status: in-progress
created: 2026-12-22
---

# 0244 — Every title reads a .bin/.cue disc image as well as a CHD

Asked for 2026-12-22 (Fedora PC): players have asked for .bin/.cue support.

## Design

- `Disc` reads sectors and tracks through `DiscImage`. `ChdImage` is the CHD reader as it was; `CueImage` lays a cue
  sheet's tracks over raw 2352-byte .bin files (one file, or one a track).
- `openDiscImage` tells the kind from the file's first bytes, not its extension, so an image the Android picker copied
  under another name still opens.
- A .bin is accepted on its own: the sheet of the same name beside it is used when there is one, otherwise the file is
  one data track, which holds everything a title reads today.
- A sheet finds its .bin beside it whatever folder or letter case it was written with, and under the sheet's own name
  when the pair was renamed.
- A refusal says why on the setup screen: a missing .bin, a file cut short, an .iso (which leaves out XA sectors).
- The setup screen's picker and the working-directory drop-in take .chd, .cue and .bin.

## Shown

- Crash Bash (one track) and Tomba! 2 (data and audio), each unpacked from its CHD with `chdman extractcd`: the track
  table and every raw data sector match the CHD's (75,774 and 174,524), and Tomba! 2's audio track is the CHD's with
  its bytes swapped, as a CHD stores it.
- Tomba! 2 on Linux (the Ally) boots from a .cue and from a bare .bin and plays its opening movie.
- Also read whole: a file a track under a sheet written on Windows, a renamed pair, and a .bin alone.

## Left

- Each title's `packaging/recomplauncher.json` and README name only `.chd`: they change with the title's next release,
  since the released builds read only CHD.
- On Android a sheet cannot reach its .bin files through the picker, so the player is told to choose the .bin.
