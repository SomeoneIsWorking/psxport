---
id: 0221
title: GPU test scenes and benchmark in the test program
status: in-progress
created: 2026-12-05
updated: 2026-12-05
---

# 0221 GPU test scenes and benchmark in the test program

Asked 2026-12-05 (Fedora), in the user's words: "I'd rather you make some test game for this type of stuff instead
of driving the games everytime, like like making a benchmark tool".

"This type of stuff" is the plan 0219 work: checking that the record path draws, reads back and restores VRAM
right, and measuring what it costs, which until now meant booting Tomba 2 and Spyro, loading bug-report states and
shooting presents.

## What it is

`psxtest_port` (`docs/testprog.md`) gains GPU scenes and a benchmark mode. The guest stays one freestanding C file
built by `tools/testprog/build_testprog.py`; no SDK, no game data, so it runs on any machine and in CI.

### Scenes with known answers

Each scene exercises one record-path rule and checks itself: the guest reads the result back through GPUREAD
(GP0 C0) or the host compares the presented image with pixels computed from the scene's own words.

| scene | what it draws | checks |
|---|---|---|
| `feedback` | a textured sprite sampling a page drawn earlier in the same frame | sampled texels equal the earlier draw |
| `copy-drawn` | a VRAM copy (GP0 80) of pixels drawn this frame | copy equals source |
| `read-drawn` | GP0 C0 of drawn pixels, compared in guest RAM | words equal the expected colours |
| `clut-drawn` | a CLUT drawn by a TILE, then used by a 4-bit sprite | sprite colours come from the drawn CLUT |
| `mask` | mask-set and mask-check draws over each other | protected pixels survive |
| `semi` | the four semi-transparency modes over a known background | blended values exact at 1x |
| `upload-mid` | an upload between draws of one frame | later draws see it |
| `state` | `state save` mid-scene, `state load`, run on | the next presents equal an unbroken run's |

### Benchmark

`PSXPORT_TESTPROG_SCENE=<scene>` with `PSXPORT_NATIVE_FRAMES` runs a fixed heavy scene unpaced for a fixed number
of frames and exits with the run-end `[perf]` lines (`perf-units`): many textured
Gouraud triangles, full-screen overdraw, semi-transparent layers, per-frame uploads. A script
(`tools/testprog/bench.py`) builds two psxport revisions, runs each scene twice per build and reports the
per-phase instruction counts and GPU work against the run-to-run spread, plus picture identity between all four
runs.

## Order

1. Benchmark mode and `bench.py` over the existing scenes plus one heavy textured scene. Done 2026-12-05:
   `bench-field`, `PSXPORT_TESTPROG_SCENE`, `tools/testprog/bench.py`, GPU counters in `tools/perf_compare.py`.
2. The checked scenes, one at a time, each landing with its expected result in `docs/testprog.md`. `feedback`,
   `copy-drawn` and `clut-drawn` done 2026-12-05 with `vramcheck` and `bench.py check`. `read-drawn`, `mask`,
   `semi`, `upload-mid` and `state` done 2026-12-05, with `bench.py check` waiting on the guest's frame counter
   (`step` replies before its frames run) and the frame driver committing on a guest word so a state load
   resumes right: the first four read back with 0 pixels differing at ires 0, two runs each; `state` stops at the
   first GP0 C0 after a load (`record_present.cpp` `RenderState::resolve`: the record image does not hold the
   restored record), a framework defect still to fix. `bench-field` is unchanged by the new guest: equal Minsn and
   GPU work to main's, pictures the same in all four runs.
3. Plan 0219 steps 6d, 6e, 7 and 8 are checked here first; Tomba 2 and Spyro are run once per step to show it
   in the games.
