---
id: 0242
title: CD Mute and Seek did nothing, so a track that ends that way read on into the next clips
status: resolved
created: 2026-12-22
---

# 0242 — CD Mute and Seek did nothing

Found through psx-spider-man issue 0056: voice clips for events that did not happen. Spider-Man ends every XA track with
CdlMute and CdlSeekP and never a Pause. A drive goes silent at the first and stops reading at the second; psxport
acknowledged both and read on, and past a track's last sector its channel holds the next clip.

## Fix

- `CdController::setMuted`: Mute silences CD audio at the drive's output (`CDC_GetCDAudioSample`), while the ring, the
  read and the drive position run on. Demute and Init undo it, and so does a title's native CdInit.
- `CdController::seek`: SeekL and SeekP end a read under way and its XA. Both paths use it, the drive's registers and
  libcd served by `StockLibcd`.
- The device bus state carries `muted` (layout 12); older layouts load demuted.

## Titles a Mute could silence

A title that mutes and relies on something else than Demute or Init to be heard again would fall silent. Scanned for a
libcd call with an immediate Mute or Demute in the main executables:

- Mute sent, and Demute sent where a track starts: Spider-Man 1 and 2, Toy Story 2.
- No Mute found: C-12, Crash 1/2/3, Crash Bash, CTR, Mega Man X4, Spyro 1/2/3, Tomba! 1 and 2.
- Not covered: Tekken 3 and Vagrant Story, where the scan found no such call at all, overlays, and a command number that is
  computed.

## Shown, 2026-12-22

- Spider-Man, a title step that ends a track early: after each Seek the read stops and no sector of the next clip is
  decoded. The captured sound keeps the clip that was asked for and has lost the ones that were not.
- Tomba! 2, from a saved state through a warp to another area: the music stops with the first area, starts in the second
  and is heard in the captured sound for the whole run.
