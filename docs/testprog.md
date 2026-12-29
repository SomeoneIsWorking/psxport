# Framework test program

A freestanding PS-X EXE built from `testprog/guest/testprog.c` with `clang --target=mipsel-unknown-none-elf`
(no SDK, no game assets) and run through the product as the title `psxtest_port`. It checks the owner
ledger, the interval verdict, the owner journal and the present cadence against draws whose owners it knows.

## Build

`cmake/testprog.cmake` (top-level psxport builds only) runs `tools/testprog/build_testprog.py`: it compiles
the one C file, links the object itself (alloc sections from `0x80010000`, `.text.0start` first, `.bss`
zero-filled, the o32 `R_MIPS_32/26/HI16/LO16` relocations) and writes the EXE to
`build/agent/testprog/psxtest/PSXT_000.01` with `testprog_identity.h`, the hash the product admits it by.

## Guest

The guest publishes its facts at `0x8001000C` (VSync, the OT, the sine table, the frame
counter, fields per frame and the field each VSync call ends, the scene words and the display buffer, and the
checked scenes' read-back), double-buffers a 16-bucket OT cleared
by DMA6 and submitted by DMA2, and calls VSync once per field. Each scene runs 240 frames, then the next:

| scene | drawer | expected rows |
|---|---|---|
| `turning-square` | `square_draw`, a turning POLY_F4; frames alternate 2 and 3 fields | `IntervalHeld/not-replayed`; presents at thirds and halves, each showing S as drawn |
| `drifter` | `drifter_draw`, a TILE stepping across the screen | `IntervalHeld/not-replayed` |
| `mmio-port` | `mmio_bar_draw`, a TILE written to GP0 | `IntervalHeld/not-replayed` |
| `block-dma-port` | `dma_bar_draw`, a TILE sent by block DMA2 | `IntervalHeld/not-replayed` |
| `reused-slot` | `square_draw` on a slot a new object takes every 12 frames | `IntervalHeld/not-replayed` |
| `overwritten-square` | `square_draw`, then `amend_draw` stores the packet's command word before submit | `IntervalHeld/not-replayed` |

Requested scenes (`planted <scene>`, or `PSXPORT_TESTPROG_SCENE=<scene>` from the first frame) stay until another is
requested. One more scene runs only when requested and never comes round in the cycle. It must end the session with a
`[render:error] draw-list cycle` line, the player's text and exit status 3, and the frame it was drawn in never
presents:

| scene | drawer | expected end |
|---|---|---|
| `looping-ot` | `looping_ot_draw`, a full-screen semi-transparent TILE in bucket 8 with bucket 3 linked back to bucket 10 | draw-list cycle, refused by `OrderingTableCursor::advance` |

`planted <scene>` on the control channel requests a scene from the next frame (`planted looping-ot`).

Before its first frame the guest runs seven divides and keeps each LO and HI: a DIVU and three DIVs behind the
compiler's `bnez`/`break 7` (and, for DIV, `INT_MIN / -1` `break 6`) guards, and three bare
ones. The cases are a zero divisor with a positive and a negative dividend, `INT_MIN / -1` and an ordinary signed
divide. `divides` on the control channel compares them with `kDivideCases` (`testprog/host/debug_menu.h`): a zero
divisor gives `LO = -1` (`+1` for a negative dividend) and `HI` = dividend, `INT_MIN / -1` gives `INT_MIN` and 0.
For the three bare cases these are the R3000A's results. The four guarded cases are not console
behaviour: an R3000A takes their `break 7` / `break 6` into the exception handler. Their expected values pin
psxport's deviation: the executor hands the guard's BREAK to `handleBreak` (`runtime/cpu/execution_services.cpp`),
which logs its code and resumes after it, so the MIPS result stands and the host does not trap.

Besides the rows above the journal holds, by design:

- one `IntervalHeld/stale-shown` and one `IntervalHeld/no-previous` row on `planted turning-square` from the first
  presents after boot, before a drawing record and a shown predecessor exist.

The program replays no draw section, so every interval is held and shows S as drawn. `ReplayRefused` has no case: it needs a guest redraw the program does not make.

## Benchmark

`bench-field` is the benchmark load, run only when requested: a 64x64 4-bit texture uploaded at boot, a CLUT
cycled by an upload from the list each frame, and four layers of 20x15 textured Gouraud quads (two `POLY_GT3`
each) over the whole screen, the back one opaque and the rest semi-transparent, their corners wobbling with the
frame: 2400 triangles a frame.

`tools/testprog/bench.py build <label> [--ref REF]` builds `psxtest_port` into `build/bench/<label>` (the working
tree, or another revision); `bench.py run <a> <b>` runs each twice unpaced at the player's settings with
`PSXPORT_DEBUG=perf`, prints `tools/perf_compare.py`'s CPU and GPU tables with each side's spread, and says whether
every run's shots equal the first. On 2026-12-05 (Fedora, Vulkan) one frame cost 45 Minsn of game logic (the
guest's 113k instructions with the record tap and gpu.c behind it) and 16 Minsn of present; a present cost 685
draws and 682 target syncs, one per semi-transparent draw, over 30 Mpx at 8x.

## Checked scenes

Requested-only scenes that draw into VRAM off screen (x 512-639, y 256-511) with direct GP0 writes after the list,
under a draw area of all of VRAM, changing every frame. After drawing, the guest reads the scene's rect back through
GP0 C0 and GPUREAD into `check_pixels` and publishes the rect (`check_rect`), the frame (`check_frame`) and the frame
the scene began (`scene_start`). `vramcheck` on the control channel works out what the scene's words drew there
(`testprog/host/checked_scenes.cpp`: tiles composited in order under their GP0 E6 mask bits, the semi-transparency
formulas on 5-bit channels, the uploaded texels, the 4-bit sprite's indices from the uploaded texture) and replies
with the count of differing pixels among those drawn and the first one.

| scene | draws | expected |
|---|---|---|
| `feedback` | a 32x32 pattern of two tiles at (512, 256), then a raw 15-bit sprite at (576, 256) sampling it | 0 of 2048 differ |
| `copy-drawn` | the pattern at (512, 320), then a GP0 80 copy of it to (576, 320) | 0 of 2048 differ |
| `clut-drawn` | 16 one-pixel tiles at (512, 400) as a CLUT, GP0 01, then a 4-bit sprite of the bench texture through it | 0 of 1040 differ |
| `read-drawn` | a variable tile, a dot, a TILE_8, a TILE_16, a flat axis-aligned POLY_F4 and a moving tile, read back as 95x31 at (513, 289): an odd x and a last word holding one pixel | 0 of 2945 differ |
| `mask` | at (512, 352): tiles under GP0 E6 0, 1 (set), 0, 2 (check), 3 (set and check), 2 over each other | 0 of 3072 differ; protected pixels keep their colour and bit 15 |
| `semi` | at (512, 432), per mode 0-3: four opaque stripes under two semi-transparent tiles in that E1 mode | 0 of 3072 differ: B/2+F/2, B+F, B-F, B+F/4 per 5-bit channel, clamped |
| `upload-mid` | at (512, 464): a tile, a 32x32 GP0 A0 upload over it, a raw sprite of the upload at +64, a tile over part of the upload | 0 of 3072 differ |
| `state` | one 4x4 cell of 96 at (512, 384) per frame, never cleared, and a list sprite showing them on screen | 0 differ; after a state load the presents equal the unbroken run's |

`bench.py check <label>` runs each paused, steps until the guest's frame counter (read through `rw` from the facts)
reaches `--frames`, since `step` replies before its frames run, and prints the replies; with `PSXPORT_DEBUG=vram`
each log shows the one resolve. For `state` it saves at `--frames`, shoots the presents 20 and 21 frames on with
`pshot`, runs 200 frames past the save so every cell is redrawn, loads, shoots the same two frames and compares
them byte for byte. Without the GP0 01 the CLUT cache keeps the first frame's dots, as the GPU does.

On 2026-12-05 (Fedora, Vulkan, ires 0 at a 3840x2160 sink), on main 91808036's framework, two runs each:
`feedback`, `copy-drawn`, `clut-drawn`, `read-drawn`, `mask`, `semi` and `upload-mid` read back with 0 pixels
differing. `state` aborts at its first GP0 C0 after any `state load`, even one straight after the save:
`RenderState::resolve` logs `96x16 at 512,384 read drawn pixels before the record image holds record 30` (the
record sequence the load restored) and stops the run, so the presents after the load are never reached.
On 2026-12-06 (Ally, offscreen), with the GPU registers written from psx-spx (plan 0219 step 8): the seven read back
with 0 pixels differing over two runs; `state` aborts the same way.

## Host

`testprog/host/` is the title: `Settings` reads `PSXPORT_TESTPROG_SCENE`, `Runtime` binds VSync, names the OT
from the facts and requests that scene, `FrameDriver` runs fields until a VSync call ends the frame's first field
(resuming after a guest `break` the executor handled) and commits once with the guest's field count; both are guest
words, so a state load resumes mid-frame with the right commit, metering game logic and present for `perf`, and
`DebugMenu` names the scene
as the journal's screen with `planted <name>` as its route.

## Check

    CC=clang CXX=clang++ uv run --frozen python tools/build.py --build build/agent
    PSXPORT_NOPACE=1 PSXPORT_SHOW_WINDOW=0 PSXPORT_DEBUG=presentseq build/agent/bin/psxtest_port

then `owners` on the control channel (or the JSONL under `PSXPORT_OWNERS_DIR`) lists the rows above and the
by-design rows, and `presentseq` shows the turning square at `t` = 1/3, 2/3, 1 and 1/2, 1 alternating, never
`t = 0`; the run-end `records:` line counts at most one `stalled` present per switch into the alternating
cadence. On 2026-11-12 a 3600-step unpaced run gave exactly that: 14 rows (6 planted, 6 scene-change, 2 boot).

## Known textures for emulators

`testprog/guest/textures.c` is a second EXE that needs no title and no BIOS: one upload per texture kind. `uv run --no-project
--with xxhash python tools/testprog/texture_names.py <folder>` builds it and prints the names an emulator with texture dumping on must
give those uploads (plan 0319).
