---
id: "0260"
title: A failed start closes without a word
status: resolved
symptom: on Windows a terminal window opens and closes after a second, and the player is told nothing
state_items: []
tags: [windows, first-run]
created: 2026-12-22
updated: 2026-12-22
---

A Spider-Man v0.2.0 player on Windows 10 reported it (Quiver, 2026-12-14), also with the disc beside the program and
dropped onto it.

## Causes

- The setup screen found no font (0232), and `runSelector` ended with status 0 when every title's screen failed. This is
  the same moment, version and system as the Spyro report that 0232 fixed; the Spider-Man player has not confirmed it.
  Fixed in v0.2.1.
- A disc dropped onto the program was an unexpected argument. Read since 0251, so from the release after v0.2.1.
- Whatever failed, the reason went only to the terminal that closed: no Vulkan driver, an unwritable data folder, a
  refused disc, a crash.

## Fix

`psx::platform::failure_notice` (`runtime/psx/platform/failure_notice.*`): a shown run that ends with an error status, or
through a failure too deep to return from, shows the last error of its log and the log's path in a message box. A crash
on Windows shows a fixed text. A hidden run never opens a box. `ProductHost::firstRun` reports a screen that failed apart
from one the player closed.

Seen 2026-12-22 in the packaged Tekken 3: on Linux for a wrong disc and no Vulkan, and on Windows through Wine for a wrong
disc and no display. The crash text has not been seen.
