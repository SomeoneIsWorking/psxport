---
id: 0236
title: Presents froze in the graphics driver at scene changes
status: resolved
created: 2026-12-16
---

# 0236 — Presents froze in the graphics driver at scene changes

2026-12-16, Fedora (RX 6700 XT, RADV, KDE Wayland): two hidden Crash 3 runs (psx-crash `scratch/autosave/c3_cont`,
load ~39) stopped presenting at a scene change until the 3 s watchdog fired. Both stood at guest pc 80011F04. The
first backtrace (kept in the Crash agent's transcript; the reruns overwrote the logs) is the main thread inside the
amdgpu CS ioctl: `RenderState::showPresentImage` → `RenderDevice::submitFenced` → `VULKAN_Submit` →
`vkQueueSubmit` → `radv_queue_submit` → `ac_drm_cs_submit_raw2` → `ioctl`.

## Causes

Two waits nobody bounded, both reproduced here with psx-crash `scratch/gpufreeze/warploop.py` (hidden, unpaced,
ires 0, fps60, 3840x2160 sink; warps scene to scene over the debug server).

1. **No bound on GPU work in flight.** A hidden or minimised window gives no swapchain image, so nothing ever made
   the CPU wait for the GPU: an unpaced run submitted presents as fast as the guest ran, and the only brake was the
   kernel, whose CS ioctl blocks once a context has 32 jobs queued until the oldest retires. With several
   processes sharing the GPU, the oldest job sits behind everyone else's queues, so one submit can wait seconds.
   Sampling the main thread (`scratch/gpufreeze/sample.py`, eu-stack every 0.1 s) of one of ten parallel runs:
   101 of 104 samples in the CS ioctl; a lone run at load 7: 17 of 266.
2. **The "non-blocking" swapchain acquire waited on the compositor.** `SDL_AcquireGPUSwapchainTexture` skips only
   when the frame fence is unsignaled, then called `vkAcquireNextImageKHR` with an infinite timeout. On Wayland with
   explicit sync that is `wsi_drm_wait_for_explicit_sync_release`, waiting for the compositor to release a buffer,
   which an unmapped window may not do for seconds. With fix 1 alone, three parallel runs all froze at the same
   warp (scene 0x07) in `acquireSink` → `SDL_AcquireGPUSwapchainTexture` → `wsi_AcquireNextImageKHR` →
   `drmSyncobjTimelineWait`.

## Fix

- `RenderState::submitPresent` (`runtime/psx/render/render_present.cpp`): every present build and show submit
  first waits for the present two presents back (a ring of four fences) through `RenderDevice::awaitRetired`, the
  5 s bounded poll `submitAndWait` already used, which latches a named GPU fault on timeout instead of hanging.
- Our SDL fork (`psxport/release-3.4.20` 1ee600d2, pinned in target-platform): the non-blocking acquire passes a
  zero timeout and returns no image on `VK_NOT_READY`/`VK_TIMEOUT`, so psxport's sink skips that show as it does
  for an idle window.

## Proof (2026-12-16, hidden, unpaced, ires 0, fps60, 3840x2160 sink)

- The reproduction that froze (three parallel warp loops, 7 scene changes each): 3 of 3 froze before the SDL fix,
  0 of 9 after (three rounds).
- Six parallel warp loops at load 36 (42 scene changes): 0 froze; 0 of 170 main-thread samples in the CS ioctl.
- Tomba 2 (`PSXPORT_AUTO_SKIP`, 906 record presents, Tomba outside his house) and Spyro 1 (1400 record presents,
  title screen): two runs each, present shots byte-identical between the runs.

## Not fixed: VRAM oversubscription

A run at ires 8x and a 3840x2160 sink holds about 1.7 GB of VRAM. Ten parallel Crash 3 runs (17 GB on a 12 GB
card) all stalled for 40-76 s when they loaded scene 0x07 together, and five tripped the watchdog in buffer
allocation and submit. That is the card evicting, not a wait in our code; agent runs should keep their summed VRAM
under the card's.

## Regression: shown windows dropped shows (fixed 2026-12-16)

The zero-timeout acquire also applied to the player's shown window: on Wayland its compositor often still held the
next image when a show came, so that show was skipped. The user reported poor performance and flicker in Spyro and
Crash the same day. `acquireSink` (`runtime/psx/render/present_sink.h`) now waits for the image on a shown window
(`SDL_WaitAndAcquireGPUSwapchainTexture`) and keeps the non-blocking acquire for a hidden one only.
