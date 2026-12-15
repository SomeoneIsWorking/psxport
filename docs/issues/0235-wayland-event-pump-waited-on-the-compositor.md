---
id: 0235
title: The Wayland event pump waited on the compositor
status: resolved
created: 2026-12-16
---

# 0235 — The Wayland event pump waited on the compositor

2026-12-16, Fedora KDE Wayland: two hidden agent runs, Vagrant Story's prologue and Tekken 3's title movie, stopped
presenting within the same 20 seconds (01:41:40 and 01:41:56 local) until the no-frame watchdog fired. Reruns were
clean. Both watchdog backtraces (`psx-tekken-3/scratch/t3work/vsB/run.log`,
`psx-vagrant-story/scratch/sceneskip/prologue/stdout.log`) are the same main-thread stack:

```
ppoll
wl_display_dispatch_queue_timeout
wl_display_dispatch_queue
PumpColorspaceEvents            (libSDL3, symbolized)
  <listener, via libffi>
wl_display_dispatch_queue_pending
Wayland_PumpEvents
SDL_PumpEventsInternal
psx::input::HostInput::drainEvents
psx::render::RenderState::showPresentImage
```

Cause: SDL's Wayland colour management answered an output's `image_description_changed` (and `wl_output.done`
for a new output, a surface's `preferred_changed`, and the second step of every deferred query) by running the
image-description query to completion on a private queue with blocking `wl_display_dispatch_queue`, from inside the
event handler. While the compositor held the answer back, `SDL_PumpEvents` did not return. Both processes hung at
once, so the trigger was compositor-wide: the HDMI display left at that moment (its audio sink was removed at
01:42:01), and KWin did not answer the query for it within the watchdog's 3 s. A shown window freezes the same way;
the hidden window's custom surface role only skips the surface query, not the output one.

Fix (our SDL fork, `SomeoneIsWorking/SDL` `psxport/release-3.4.20` 00099823, pinned in target-platform): every colour
query is asynchronous on the default queue: the request is sent and its `ready`, `information` and `done` events
arrive in later pumps, which update the window or display HDR properties as before. No event handler waits on the
compositor.

Proof, 2026-12-16 (Fedora KDE, hidden, unpaced, ires 0, fps60, 3840x2160 sink): the hang needs a compositor output
event, so boots alone do not reproduce it: 20 Tekken 3 boots hung 0 times before the fix and 0 after. With
`WAYLAND_DEBUG=client` the output query before the fix ran start to `done` in 3 ms on the private queue inside one
handler; after it, the same query runs on the default queue, and its `done` arrives 218 ms later, with the run's
other Wayland traffic and presents continuing in between, so a withheld answer no longer stalls the pump. Tomba 2
(1015 presents) and Spyro 1 (1348 presents, 926 record presents) present normally on the new SDL.
