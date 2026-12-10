---
id: 0223
title: A crash leaves no report
status: resolved
created: 2026-12-08
---

# 0223 — A crash leaves no report

User, 2026-12-08, after Tomba! 2 crashed on the Ally (psx-tomba 0131): a crash should leave more, such as
input logs.

The input was there (the shown-run pad sink, `scratch/bin/pad_session.pad` under the install), but nothing tied it
to the crash: the backtrace went only to stderr (the journal), the log to `last-run.log`, the card to user data, and
each had to be fetched from the Ally by hand.

Fix: `CrashReport` (`runtime/psx/debug/crash_report.*`) arms when a title's pad session starts in a run that keeps
reports. A fault (SIGSEGV, SIGABRT, SIGBUS; the unhandled-exception filter on Windows), a watchdog timeout or a spin
fault now leaves `<user data>/<title>/bug-reports/<session start>-crash/` with report.json and README.md (build, card
sha256, the replay command), backtrace.txt (the report text, guest pc/ra/sp, host backtrace), log.txt (the log's
last 8 MiB), repro.pad (the recording from boot to the crash), settings.ini and memcard.mcr. A clean exit removes
the draft; one left by a killed process is pruned at the next start.

Open: only pad 1 is recorded; a session with a second pad (Tomba! 2's Charles co-op) does not replay its port-2 input.
