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
