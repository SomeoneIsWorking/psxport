# 0218 — Measuring CPU and GPU cost

User, 2026-12-03, Fedora: "I think you can make a more efficient renderer, in zelda3d-revamps, we added native
rendering to render grass more efficiently for example also coupled with some rendering tricks, you can do the same
thing with shadows, we don't have to be limited by PSX for anything / What I actually need is to be able to measure
performance costs both CPU and GPU sides".

## Need
The cost of each feature (shadows, sea and sky, interpolation, record rasterization), on the CPU and on the GPU, read
from the running product.

## What exists
`PSXPORT_DEBUG=perf` (`docs/presentation.md` Cost and cadence): CPU instructions per logic frame by phase, GPU work
counts per present, GPU time per submit label only by waiting on each fence (`gputime`, which serializes CPU and
GPU), and RenderDoc captures. All of it is agent-run and headless; none shows in the game.

User, 2026-12-03, Fedora: "Oh the numbers are for you, I don't have any way of optimizing this even if I had the
numbers, I can only show you like here the performance drops a ton". The meter is agent tooling: headless runs, run-end
lines, no in-game display.

## Design
GPU time per pass without serializing: GPU timestamp queries around each pass (shadow map, sea and sky, record,
present build), read back a few frames later, reported at run end beside the CPU phase lines. SDL_GPU has no
timestamp queries, so they are added to our SDL fork.
