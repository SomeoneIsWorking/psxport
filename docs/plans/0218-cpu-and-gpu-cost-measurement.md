---
id: 0218
title: Measuring CPU and GPU cost
status: in-progress
created: 2026-12-03
updated: 2026-12-05
---

# 0218 — Measuring CPU and GPU cost

User, 2026-12-03, Fedora: a more efficient renderer is possible, as zelda3d-revamped drew grass natively with
rendering tricks; shadows can do the same, and nothing has to stay within PSX limits. What is needed is measuring
performance cost on both the CPU and the GPU.

## Need
The cost of each feature (shadows, sea and sky, interpolation, record rasterization), on the CPU and on the GPU, read
from the running product.

## What exists
`PSXPORT_DEBUG=perf` (`docs/presentation.md` Cost and cadence): CPU instructions per logic frame by phase, GPU work
counts per present, GPU time per submit label only by waiting on each fence (`gputime`, which serializes CPU and
GPU), and RenderDoc captures. All of it is agent-run and headless; none shows in the game.

User, 2026-12-03, Fedora: the numbers are for the agent; the user cannot optimize from them and can only point
at where performance drops. The meter is agent tooling: headless runs, run-end
lines, no in-game display.

## Design
GPU time per pass without serializing: GPU timestamp queries around each pass (shadow map, sea and sky, record,
present build), read back a few frames later, reported at run end beside the CPU phase lines. SDL_GPU has no
timestamp queries, so they are added to our SDL fork.

## State (2026-12-03)
Built: SDL fork `a2aa5129` (timestamp pools, Vulkan, host query reset), `GpuTimer` with one label per pass and the
shadow map its own (`record shadow map`). Tomba 2 town (`scratch/i0092/stops/s2.state`, judgement settings, unpaced):
the shadow map is 0.04 ms of GPU per present against 6.7 ms for the record draw, so the shadows' cost is the CPU's guest
rerun (Tomba plan 0073). Still to do: timestamps on the Metal and D3D12 backends.
