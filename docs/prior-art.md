# Prior art

Outside work that bears on the framework or on more than one title. Per-title decomps, symbol maps and
ports live in each title's `docs/prior-art.md`; check those before RE on a title. Where a reference and a
measurement disagree, the measurement wins.

| project | URL | kind | license | what we take | notes |
|---|---|---|---|---|---|
| OpenDriver2/PsyCross | https://github.com/OpenDriver2/PsyCross | native reimplementation of the Psy-Q SDK (`libgte`, `libgpu`, `libspu`, `libcd`) | MIT | behaviour reference for SDK semantics | Submodule `external/psycross`, never built. Different architecture from our SDK layer. |
| sozud/psy-q-decomp | https://github.com/sozud/psy-q-decomp | matching decomp of the PS1 Psy-Q libraries | not checked | names for identifying stock library functions | Check the license before taking anything. |
| RetroPortingToolKit/psxrecomp | https://github.com/RetroPortingToolKit/psxrecomp | static-recompilation PSX port framework (Tomba 2, Ape Escape, Vigilante 8 ports) | PolyForm Noncommercial 1.0.0 | design of interpolation: sandboxed replay of the guest draw section with blended tracked state (`docs/RENDER_PASSES.md`, `runtime/include/render_pass_motion.h`), PGXP places for depth | Design only, never code. Our route: `docs/plans/replay-interpolation.md`. |
| psx-spx (Martin Korth's nocash PSX specifications) | https://psx-spx.consoledev.net | hardware reference | no licence stated; we take facts only | GPU registers, GPUSTAT bits, GP1 commands, GPUREAD and video timing; GTE behaviour: register ports, command math, FLAG bits, saturation, the UNR divider and its seed table formula, the MVMVA far-colour and garbage-matrix quirks | `runtime/psx/cpu/gte/` implements these from this description; where it and Beetle disagree (the 44-bit MAC bound), it wins. |
| libretro/beetle-psx `gte.c` (Mednafen) | https://github.com/libretro/beetle-psx-libretro | emulator GTE | GPL-2.0+ | oracle only: `tools/oracle/gte_compare` builds the vendored file beside our engine and compares them op by op | Never copied into psxport's own files. psxport's engine was first written with it open, so it was re-expressed from psx-spx (divider, seed table, one 44-bit check). |
| libretro/beetle-psx `gpu.c` (Mednafen) | https://github.com/libretro/beetle-psx-libretro | emulator GPU | GPL-2.0+ | oracle only: built inside the console oracle (`tools/oracle`), never the product | Never copied into psxport's own files, and nothing in them follows it any more. Code first written with it open was re-expressed from psx-spx's GPU chapter on 2026-12-06 (issue 0220): `gpu_registers`, `gpu_read_port`, `scanline_clock` and the record tap's FIFO bits and CLUT cache (GPUSTAT, GP1, GPUREAD, timings), and the record rasterizer's triangle setup (core vertex, slopes, mirrored-blit offsets), line walk and blend (`record_raster_setup`, `record.frag`), pictures unchanged. |
| Themaister/parallel-psx | https://github.com/Themaister/parallel-psx | Vulkan PSX renderer | MIT | the idea of moving a mirrored blit's texel interpolant to the far side of its texel at scale (`mirroredTexels`), as Beetle credits it | Idea only. |
| DuckStation | https://github.com/stenzek/duckstation | emulator | CC BY-NC-ND 4.0 | the idea of holding a triangle's texels to its vertices' UV range (`addTriangle`) | Idea only, never code. |
| PGXP (iCatButler, in beetle-psx `pgxp/`) | https://github.com/libretro/beetle-psx-libretro/tree/master/pgxp | sub-pixel GTE precision | GPL-2.0+ | the idea of keeping each projection's unrounded place beside the rounded SXY word | The place math in `GteEngine::projectVertex` is the projection itself in float; no PGXP code. |
| tyscorp/openpete (OpenPete) | https://github.com/tyscorp/openpete | Spyro 1/2/3 native PC port: MIPS statically recompiled to C at build time, a Vulkan renderer drawing from gameplay state; releases for Windows and Linux (v0.5.1, 2026-12-15) | MIT (repository opened 2026-11-20) | renderer, presentation and menu design for Spyro; code may be copied with attribution | Static recompilation, so not psxport's route (the original binary runs on psxport's executor); prior art above the CPU. |
| decomp.dev | https://decomp.dev | progress tracker for matching decomps | — | discovery | Lists Tomba! 1 (`hansbonini/psx_tomba`) and Vagrant Story. psxport measures RAM parity, not object identity, so it has nothing for `objdiff` to report. |

## Per-title docs

| title | doc | strongest source |
|---|---|---|
| Spyro 1/2/3 | `spyro/docs/prior-art.md` | TheMobyCollective `spyro-1`/`spyro-2`/`spyro-3`, CC0, same executables |
| Crash 1/2/3 | `crash/docs/prior-art.md` | `khasinski/crash-bandicoot-decomp` (Crash 1, no license: names only) |
| Crash Team Racing | `ctr/docs/prior-art.md` | CTR-ModSDK `gcc-syms926.txt`, GPL-3.0, matches `SCUS_944.26` |
| Crash Bash | `crashbash/docs/prior-art.md` | |
| Tomba! 1/2 | `psx-tomba/external/tomba1-decomp/docs/prior-art.md`, `psx-tomba/external/tomba2-decomp/docs/prior-art.md` | `psx_tomba` (no LICENSE), Tombi-Decomp (MIT), mstan recompilations: names and boundaries only |
| Spider-Man 1/2 | `spider1/docs/prior-art.md` | |
| Toy Story 2 | `toystory2/docs/prior-art.md` | PeriBluGaming/ToyStory2Recomp seeds match our entry `0x80082D60` |
| Tekken 3 | `tekken3/docs/prior-art.md` | Tek3Ex (MIT) patterns locate the `TEKKEN3.BNS` table on our USA build |
| Vagrant Story | `vagrant/docs/prior-art.md` | vendored CC0 `rood-reverse` |
| Mega Man X4 | `megamanx4/docs/prior-art.md` | vendored AGPL `mmx4`; never lift it into psxport |
| C-12 | `c12/docs/prior-art.md` | |

## Newer native ports to check

Noted 2026-12-21 (Fedora PC): many PSX ports have appeared since psxport started; OpenPete (above)
went open source and now covers all three Spyro games. What this page says about them so far comes
from READMEs, sites and trackers, not their source. Pending, not started: a feature-by-feature
comparison of each title's existing ports with the port here, read from their source
(re-harness `game-port-structure`, Other ports of the same title), recorded in each title's prior
art and reported to the user. Known candidates: OpenPete (Spyro 1/2/3), psxrecomp's Tomba 2,
ToyStory2Recomp, a native Crash Team Racing build from CTR-ModSDK and a Crash Bash PC port; the
other titles still need a search.
