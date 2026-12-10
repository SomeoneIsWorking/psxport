---
id: 0227
title: A run closed by its launcher left a crash draft
status: resolved
created: 2026-12-10
---

# 0227 — A run closed by its launcher left a crash draft

User, 2026-12-10, on the Ally: beside Tomba! 1's save-error report sat `20261210-085410.draft/`, a "crash" report with
only report.json, README.md, settings.ini and memcard.mcr; the backtrace.txt, log.txt and repro.pad its README lists
were missing.

Nothing crashed. The draft is the one `CrashReport` (issue 0223) arms at the session's start, 08:54:10Z; the
save-error report is that session's pad frame 34844, 9 min 42 s later. The Ally's journal shows the launcher closing
the game at 09:04:08Z: SIGTERM, the watchdog's INTERRUPT report, `_Exit(130)`. An interrupt is not a crash, so the
crash writer did not run, and `_Exit` skips the destructor that removes the draft, so the folder stayed until the
next start's prune. Until then it read as a crash report that had lost its files.

Fix: `Watchdog::recordCrashes` takes the crash report's discard beside its writer; an interrupt calls it, and
`CrashReport::discard` removes the files the armed draft holds and its folder with handler-safe calls
(`watchdog_host::removeFile`, `removeDirectory`). A crash still moves the draft to its report with all its files.
