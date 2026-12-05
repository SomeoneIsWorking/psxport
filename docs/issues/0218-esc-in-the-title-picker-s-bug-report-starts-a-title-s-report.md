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

Status: resolved (2026-10-27, `0d94e4d8`, `6d782a54`).

## Resolution
The main session's stage 1 (`0d94e4d8`, the bug-report session and picker runtime) took this report, and the input
injection pass (`6d782a54`, one `HostInput` per process) reproduced it in a hidden run on 2026-10-27: from the title
picker, B opened exactly one form, Escape closed it, and no title started its own report ("Your original bug was
already fixed by the earlier stage 1 work, so it no longer reproduces"). The B, Escape, B case it found is 0182.
Both commits are on `main`, and since `7f0b2db9` (2026-11-25) the picker holds one host `Game` and still panels, so
no title session is running to queue a report.
