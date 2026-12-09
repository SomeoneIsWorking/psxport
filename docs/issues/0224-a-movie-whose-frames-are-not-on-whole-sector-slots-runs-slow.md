---
id: 0224
title: A movie whose frames do not sit on whole-sector slots runs slow against its audio, and its guest fields stay one per frame
status: resolved
created: 2026-12-09
---

# 0224 — A movie whose frames do not sit on whole-sector slots runs slow against its audio

Tekken 3's title movie (psx-tekken-3 issue 0028) ended after 1,950 frames at guest field 2,150, 104 s after it
began, while its XA audio is 98.24 s.

## Measured (the stream, LBA 232,356, 14,736 sectors)

1,950 frames of 256x224 (6 or 7 chunks each), 1,842 XA sectors (37.8 kHz stereo, one every 8 sectors), 97 empty
sectors at the end. At the double-speed drive's 150 sectors/s that is 6.667 ms a sector, 98.24 s in all, and
frames 15 sectors per 2: 20 fps, three fields a frame. Frame ends sit 6, 7 or 8 sectors apart, so the stream has
no whole-sector slot; `MovieClock` took the first pair of frame ends whose distance divided evenly (8 sectors over
one frame) as the slot, and every frame came 8/7.5 of its time late: 104 s of picture over 98 s of audio.

The movie's frames were also the guest's fields: each `Fmv::step` presents one frame, and the titles' movie
branches delivered one field per step (Tekken 3 committed a present of the guest's own display as well), so 1,950
frames took 1,950 guest fields instead of about 5,850.

## Fix

- `MovieClock` keeps a slot only when every exact frame end in the leading sectors sits on that one whole-sector
  grid; otherwise each frame is due when its last chunk has been read, which is when libpress `StGetNext` hands it
  over (Tekken 3's `MovieStep` spins on it, `0x800E1D0C`).
- `Fmv::stepFields()` is the display fields the last step covered (the shown frame's hold, or the wait to the end);
  a frame driver delivers them while `presenting()`. `endAtFrame(n)` ends a movie when frame n has been read, for a
  player that stops at its own frame count.
- The end of a movie waits on the field grid like a frame, so its fields are whole.

Tomba! 2's LOGO and OP keep their 5-sector slots and their schedules (LOGO: 255 frames two fields apart, 8.53 s,
as before).

## Tomba! 2 and Toy Story 2 deliver the movie's fields (2026-12-09)

Both frame drivers deliver a turn's fields at the top of the next turn, so `Fmv::takeStepFields()` hands over what
the steps since the last take covered (nullopt when no movie ran): the opening turn's 0 fields and the wait after
the last frame included, and a movie that ends and a next one that begins in the same turn add up.
`FramePresenter::commitUnpresented(core, fields)` rotates the fence and advances the guest's display fields, the
two lines each title had. The `begin` and `done` lines name the guest field the movie begins on (after any fields
an earlier movie still owes) and the one its fields end on.

- Tomba! 2 (`FrameDriver::runPass`, `BootCards`): the frame's per-field work (sequencer tick, SPU, the guest's
  VBlank callbacks) runs the movie step's fields instead of the cadence's two. LOGO: 255 frames over 514 fields
  (guest field 610 to 1124, 8.59 s against the stream's 8.58 s: first XA sector plus 8.53 s of XA); OP: 2026 frames
  over 4046 fields (1138 to 5184, 67.64 s against 67.62 s), twelve frames held one field where the 59.82 Hz field
  grid slips under the 30 fps stream. A Start skip ends OP at frame 32 after 64 fields.
- Toy Story 2 (`CoreFrameBoundary::displayFieldQuota`): the intro movies, chained in one guest call, take 881, 935,
  728 and 1825 fields; the guest's VSync count goes 1203, 2084, 3019, 3747, 5572, each step the movie's fields. All
  four streams keep whole-sector slots under the stricter check (acti 5 sectors, dlogo 15, tt 6, traler2 10) and
  play at their stream's rate (dlogo 156 frames six fields apart, as the console oracle of psx-toy-story-2 issue 58
  shows).

Tekken 3's `CoreMachine::commitMovieFields` calls `commitUnpresented(core, fields)` too (psx-tekken-3, 2026-12-09):
the title movie still runs guest field 199 to 6008, 1,941 frames (`psx-tekken-3/scratch/t3helper/run.log`).
