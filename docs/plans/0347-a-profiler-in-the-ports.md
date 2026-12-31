---
id: 0347
title: A profiler built into the ports
status: planned
created: 2027-01-01
---

# 0347: A profiler built into the ports

The user on 2027-01-01, after `perf` refused call graphs and could not attach to a hidden run (psx-tomba 0200): the ports need a profiler
of their own.

## Design

- Every frame is timed always, in player builds too: guest code, replay, planning, the wait for the GPU, each GPU pass, and what the frame
  was late by. A ring keeps the last seconds.
- **Waits have names.** A read-back of drawn VRAM, a full queue, a fence, a file: who asked, for which pixels, and how long the frame stood
  still. The mine's slowdown was found only by a list of hot functions, which does not show a wait.
- The draw list by its owner: polygons, draws and pipeline changes for each site, named, so "88% of this frame is chain links" is one line.
- A sampler inside the process (a timer signal per thread, frame pointers), with no privilege and no outside tool; guest code by its
  address and native owner.
- On screen: a graph a player can switch on, frames past their time marked, the largest owner named.
- **In a bug report:** the last seconds of the ring go into every report, so a report of a drop says what the frame waited for. The report
  endpoint (0345) answers with it too.
- A warning in the log when a frame is late several times running for one reason (0333's kind).

Built on what is there: Lucent's `WorkClock` and `[perf]` lines, `GpuPerf`, the draw list of a report (`draw_list_report`).

## Order

1. Named waits and the ring, written into bug reports. 2. Draws by owner. 3. The graph. 4. The sampler.
