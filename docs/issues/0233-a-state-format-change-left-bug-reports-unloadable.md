---
id: 233
title: A state format change left bug reports unloadable
status: resolved
created: 2026-12-15
updated: 2026-12-15
---

# 0233 — A state format change left bug reports unloadable

User, 2026-12-15, Fedora: eleven Mega Man X4 reports sat unfixed because their saved states no longer loaded
after psxport's state format changed (psx-mega-man-x4 0064); a format change must never block a report again.

## Cause

Every section reader refused any layout byte but the one the build writes (`BlobReader::expectLayout`), a section
added later (`textures`, `d84e41a9`) was required of every file, and a title section loaded only at the exact
version the title writes. Each bump therefore stranded every report filed before it.

## Fix

- `BlobReader::layout(section, oldest, current)` reads a range; a bump keeps reading the layout before it.
- The bus sections read layouts 8 to 10: 8 has no card async flag (false), 9 no DualShock state (digital pad,
  out of configuration mode, no motor mapped).
- A section a file lacks restores its power-on state when it has one (`textures`: no live uploads).
- `NativeStatePort::oldestVersion()` and `loadVersion()` let a title read its older versions.
- The bug-report README no longer says the state loads only on the recording build.

Proof: Tomba! 2, a state saved on this build and the same state rewritten to bus layout 9 without the `textures`
section both load (`state load`) and the guest runs on after each (`scratch/statecompat/` in psx-tomba). Rechecked 2026-12-15: a Tomba! 2 bug report made on HEAD from the field (`key b`) loads on HEAD (17 sections) and Tomba walks on after it (psx-tomba `scratch/fwcheck/rep4`, `rep5`).

Not covered: GPU layouts before 15 (before `3cef0b7f`, 2026-12-10) carry Beetle's gpu.c state or a per-entry row
parity, so those reports are reached through the title's warps.
