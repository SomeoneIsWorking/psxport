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
