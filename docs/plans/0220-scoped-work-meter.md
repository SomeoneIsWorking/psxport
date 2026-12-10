---
id: 0220
title: Scoped work meter
status: in-progress
created: 2026-12-05
updated: 2026-12-05
---

# 0220 — Scoped work meter

User, 2026-12-05 (device not named), on psx-tomba issue 0105, after the Ally refused perf call graphs without root:
asked whether the framework could report those itself.

## What it is

`PSXPORT_DEBUG=perf` already reports instructions per logic frame by phase (`[perf] cpu`) from Lucent's
`ThreadWorkCounter`, which counts at the host's default perf access (no root, no sampling). The meter gains named
scopes nested inside the phases: each owner that does a frame's work opens one at its entry point (the GP0 device
step, the record tap, the planner, the encode, the replay's rollback, the GTE, guest stores), and the run end prints
a tree of inclusive and self instructions per logic frame, p50 and total, like the phase lines.

- The counter is read in user space (the perf mmap page and `rdpmc`) so a scope costs tens of instructions; where
  that read is unavailable the meter keeps phases only and says so.
- Scopes are compiled in and do nothing unless the `perf` channel is on; no scope sits inside a per-word or per-pixel
  loop.
- The tree is the product's own report, the same on the Ally, Fedora and any host the phases already run on.

## Check it

The town (`psx-tomba/scratch/i0092/stops/s2.state`) with `PSXPORT_DEBUG=perf`: the scopes of each phase add up to
the phase within the meter's own cost, and two runs give the same tree within the run-to-run spread.

## Done

2026-12-05: `GpuPerf::WorkScope` and the `[perf] cpu work` lines, metered with the phases' clock (a `read` of the
thread's counter per scope end, so scopes stay at owner entries). Tomba! 2 town, two runs agreeing: ot-submit 36.7
Minsn per logic frame (all of the `other` phase), record-plan 44.0 over two plans, record-show self 12.6,
record-commit self 11.3, replay-undo 1.5. Still open: `rdpmc` reads, so finer scopes cost less.

2026-12-06: the `WorkScope` code above never reached main (only these docs did). `GpuPerf::operations()` is now
Lucent's `OperationMeter` on the phases' clock, reported as the run-end `[perf] op` lines; its first owners are the
overlay menu's `overlay-update` and `overlay-draw` (issue 0222). The owners named above are still to be scoped.
