---
id: 0279
title: Guest time spent inside a native call is not charged to the caller's budget
status: open
symptom: a screen that polls in a loop without a VSync wait runs many times too slowly when a function in that loop is overridden
state_items: S013
tags: executor,timing,overrides
created: 2026-12-24
updated: 2026-12-24
---

# 0279 — Guest time inside a native call is not charged

`GuestExecutor`'s loop (`runtime/cpu/guest_executor.cpp`, `BoundaryReason::HostDispatch`) adds the cycles consumed so
far to a native call's result, but when the call returns to the guest it goes on with its own count: the cycles of guest
code the native call ran are dropped.

Found in Spider-Man (psx-spider-man 0062): the comic cover before a chapter polls the pad without waiting, the pad read
was overridden, and a display field there took 0.42 s. The title now overrides the read only for the callers that need it.

To do: charge the nested cycles, then compare traces and frame counts on Tomba! 2 and Spyro, since every title that calls
the original from an override gets less guest work per field.
