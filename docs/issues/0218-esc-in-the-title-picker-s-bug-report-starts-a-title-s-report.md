---
id: 0218
title: Esc in the title picker's bug report starts a title's report
status: resolved
created: 2026-12-05
updated: 2026-12-05
---

# 0218 — Esc in the title picker's bug report starts a title's report

User, 2026-10-23, Fedora (feedback report `20261023-181736-if-you-open-bug-report-during-title-select-then-p`, Spyro): "If you open bug report during title select then press ESC, it also starts bug report for individual titles"

## Reproduction

The report folders (`~/.config/psxport/bug-reports/20261023-181736-if-you-open-bug-report-during-title-select-then-p` and the others named) hold the screenshot the user marked (`screen.png`),
the machine state at the report (`state.bin`, loaded with `PSXPORT_LOAD_STATE`) and the input up to it.

Status: resolved. Owner: `runtime/psx/debug/bug_report_session.cpp` (`BugReportSession::report`).

## Reproduction on HEAD (psxport `d92e3168`)

The original report was resolved on 2026-10-27 (`0d94e4d8`, `6d782a54`): no title session runs during the
selector to queue a second report. A 2026-12-05 pass found the selector's own report aborting instead.

The report was filed when each selector panel was a running title Game; panels no longer run (issue 0181,
superseded), so there is no title Game during the selector to take a second report. On HEAD the selector's report
never reached its form: B in the Spyro selector aborted the process (`vram:error ... read drawn pixels before the
record image holds record 0`, then SIGABRT) from `psx::state::saveToFile` inside `BugReportSession::attachCaptures`.
Driver: `psx-spyro/scratch/picker-0218/repro.py` (control-channel `key B tap`, `key Escape tap`, hidden, sink
3840x2160).

## Cause

`BugReportSession::attachCaptures` took every guest capture (machine state, pad recording, card, owner journal,
draw list) for the selector's host Game, which runs no guest and has no record image to save.

## Fix

`attachScreen` (screenshot, motion clip, present frame, build) runs for every report; `attachGuest` (the rest) only
for a Game running a title (`Game::title`, null for the selector).

## Proof

Fixed build, hidden, unpaced, sink 3840x2160, `pshot` after each step
(`psx-spyro/scratch/picker-0218/pshots/sheet.png`, `psx-tomba/scratch/picker-0218/pshots/sheet.png`):
- Spyro selector: B shows the report form over the selector with its screenshot and clip; Escape logs
  `report cancelled; nothing saved` and returns to the selector; Return starts Spyro the Dragon (Insomniac intro)
  with no report opened; Escape there opens the options menu, not a report. No draft folder remains.
- Tomba selector: the same B, Escape, Return; the form shows, cancels back to the selector, and Tomba! boots to its
  Whoopee Camp logo with no report.
