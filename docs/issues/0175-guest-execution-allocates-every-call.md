---
id: 0175
title: guest execution allocates on every native and host-service call
status: open
created: 2026-10-21
updated: 2026-12-05
---

# 0175: guest execution allocates on every native and host-service call

Status: open. Owner: `runtime/cpu/execution_exit.h` `ExecutionResult`, `runtime/cpu/native_dispatch.cpp`,
`runtime/cpu/side_effect_journal.*`, `runtime/cpu/guest_call_census.*`, `runtime/hle` `returnFromException`.

## Observed
Found by psx-spyro 0196 pass 6 after 0173's fix: malloc calls on the main thread over a 10 s gdb window of Spyro 1
`warp 10` gameplay (`scratch/judder-pass6/alloc-s1b`) and Spyro 2 `warp 21` (`alloc-s2`). Producers, the composer,
record sealing, the OT walk and (since the 0173 review fix) the window allocate nothing in steady state; what
remains is guest execution, plus host work listed after the table:

| site | Spyro 1 | Spyro 2 |
|---|---|---|
| `completeHostLeaf` builds `ExecutionResult::detail` from the native's name | 7248 | 1821 |
| `dispatchGuestHostService` `ExecutionResult` detail | 7248 | 2185 |
| `SideEffectJournal::append` | 0 | 546 |
| `GuestCallCensus::recordCompleted` | 360 | 549 |
| `__cxa_allocate_exception` in `hle::returnFromException` (an exception per BIOS exception return) | 240 | 365 |

Host side, `fix-alloc-s1` (build `7b6f31f+psxport-de34a6cf`, 10 s, load 1.16-1.20): the Vulkan driver's own
submit and swapchain acquire (`radv_queue_submit`, `vk_queue_submit_*`, `wsi_create_sync_for_image_syncobj`, about
5000 in all, outside our code), Lightrec compiling cold blocks (`jit_alloc`, `lightrec_malloc`, about 1000), and
`GpuPerf::presentSummary` formatting its string every 600 presents (1), which it builds before the `playcheck`
debug channel is checked.

## Proper fix
`ExecutionResult::detail` a `std::string_view` over a static or registered name (or an enum), the census and journal
keeping fixed or reused storage, and the HLE exception return a bounded executor exit rather than a C++ throw. `GpuPerf` formats its summary
only when the channel is on.

## Partial fix (2026-10-28)
Counted per fence from boot on all eleven products (an `LD_PRELOAD` malloc counter, fences 1200-2400 differenced,
stacks sampled; `scratch/cost-audit/`, reduced stacks in `stk-new/*/alloc_top.txt`).
- `ExecutionResult::detail` is set only on an exit that is not a return: `completeHostLeaf`, `invokeNativeFunction`,
  `dispatchGuestHostService`'s withheld and null-callback returns, the executor's guest-return boundary and `LoadExec`
  return without one. No sampled stack reaches the dispatch paths.
- Host side: `HostInput::rescanControllers` called `SDL_GetGamepads` on every poll; it rescans on a gamepad added or
  removed event `drainEvents` saw, or a change of the physical-pad setting.

Still open, in this issue's scope:
- `hle::returnFromException` throws once per interrupt return that takes a custom exit; the fix is a typed executor
  exit.
- `SideEffectJournal::append`, `GuestCallCensus::recordCompleted` and `GpuPerf::presentSummary` were not re-examined.
- Outside our code: radv inside `SDL_SubmitGPUCommandBuffer` and the swapchain acquire (about 60% of Crash 1's count)
  and Lightrec compiling cold blocks, which falls to zero on a compiled screen.

## Session transcripts (2026-12-05)
Transcripts: filed 2026-10-21 ("filed this as psxport 0175 and did not fix it"); no later session reports the `returnFromException` throw replaced (`bios_interrupt.cpp` still throws at HEAD).
