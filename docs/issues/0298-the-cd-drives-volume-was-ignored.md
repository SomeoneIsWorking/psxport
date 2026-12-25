---
id: 0298
title: The CD drive's own volume was ignored, so music set with it always played at full
status: resolved
symptom: a game's Music setting does nothing, music plays on at 0, CD music does not fade
tags: [audio, cd]
created: 2026-12-25
updated: 2026-12-25
---

# 0298 — The CD drive's own volume was ignored

Found through psx-toy-story-2 issue 0095. A drive mixes its decoded sound through four volumes before the SPU gets it (libcd's
CdMix): left to left, left to right, right to right, right to left, 0x80 being all of it. psxport took the register writes and
used none, so CD music and XA voices played at full whatever a game had set.

## Fix

- `CdController::write` keeps the four volumes and makes them current when the apply bit (bank 3, port 3, 0x20) is written.
- `CdVolume::apply` mixes and clamps each pair in `CDC_GetCDAudioSample`, after Mute.
- The device bus state carries both sets (layout 14); older layouts load at full.
- The `cdc` channel logs every volume a game applies.

## What each title does with it

Loudness per second of the captured sound, the new build beside the installed one, after a warp into a level:

| title | volumes it sets | heard |
|---|---|---|
| Toy Story 2 | the Music setting | 8: a third of the old loudness; 0: effects only |
| Spider-Man 1 | 0xC0 for its films, 0xB4 of the left channel on both sides for a voice, 0 between | in every part it was heard in before |
| Spider-Man 2 | 0xC0, 0 between, 0x80 | the same |
| Mega Man X4 | 0x7F down to 0 in steps | the music, now with its fades |
| Tomba! 1 | 0x7F and 0 | the same |
| Tomba! 2, Vagrant Story, Crash Team Racing | full | the same |
| Tekken 3 | 0x70, 0x64 and 0x5F, down to 0x14 while paused | the music, quieter, now dipping in the pause menu |
| Crash Bash | not seen to set any | the same |
| Spyro 1/2/3 | 0x80 and 0x7F | the same |
| C-12 | 0x22 to 0xB0, 0 between | the same parts, some louder than before, now with their fades |

Crash 1/2/3 were not measured.
