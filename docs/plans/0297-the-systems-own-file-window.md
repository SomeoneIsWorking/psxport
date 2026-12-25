---
id: 0297
title: The first-run setup opens the system's own file window
status: planned
created: 2026-12-25
---

# 0297 — The system's own file window in the first-run setup

The user wants the ports to choose the disc in the system's own file and folder window, also with a controller. setup-ui has it since its
393022c (`setup_ui::SystemDialog`).

## Design

- `runtime/psx/host/first_run_setup.*` opens `SystemDialog`. The chooser drawn by setup-ui stays only for `Failed` (the system has no such
  window) and for folders on Android.
- `vendor/setup-ui` moves to a revision with `SystemDialog`.
- Agent runs set `SDL_FILE_DIALOG_DRIVER=none` where `agent_environment` (`tools/port/launch_environment.py`) sets the rest.
- Each title takes it with its next release; none is released for it alone.

## Not seen yet

On Windows, on macOS and with the real Linux portal. Wine shows the Windows side as far as it goes.
