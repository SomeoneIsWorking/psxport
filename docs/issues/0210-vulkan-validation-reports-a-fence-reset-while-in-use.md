---
id: 0210
title: Vulkan validation reports a fence reset while it is in use
status: resolved
created: 2026-11-27
updated: 2026-12-22
---

# 0210 — Vulkan validation reports a fence reset while it is in use

Status: resolved 2026-12-09. Owner: the SDL fork's Vulkan backend (its fence pool).

## Observed
Tomba! 2, the 2026-11-20 village culling report's `state.bin`, `PSXPORT_GPU_DEBUG=1`, RX 6700 XT (RADV), 40 frames:
`VUID-vkResetFences-pFences-01123` (a fence reset while queue work that signals it is still pending), 20 times,
until the layer's duplicate limit. Both the system SDL 3 and the pinned fork (4a641027) show it, so it is older
than the fork's in-pass read.

## Cause and fix
`RenderDevice::release(lastPresentFence_)` drops the only reference to a fence whose submission is still pending; SDL put it
back in its pool and the next submit reset it. Since `SomeoneIsWorking/SDL` 4fbabc58 (in the pin) a pooled fence is reset
and reused only once `vkGetFenceStatus` says it signaled. Zero validation messages on Tomba! 2 (400 frames) and Spyro 3
(1300), from 10; the measurements are in plan 0219.

## Session transcripts (2026-12-05)
Transcripts show nothing after the 2026-11-27 finding; the fence has not been traced.
