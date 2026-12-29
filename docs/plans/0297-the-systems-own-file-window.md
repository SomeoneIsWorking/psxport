---
id: 0297
title: The first-run setup opens the system's own file window
status: in-progress
created: 2026-12-25
updated: 2026-12-25
---

# 0297 — The system's own file window in the first-run setup

The user wants the ports to choose the disc in the system's own file and folder window, also with a controller. setup-ui has it since its
5469b42 (`setup_ui::View::choose`), with a list on the setup page for a system without that window.

## Design

- `runtime/psx/host/first_run_setup.cpp` `DiscQuestion` asks with `View::choose` and reads `View::take_choice`; the page keeps running
  while the system's window is open. psxport has no desktop chooser of its own.
- Android keeps SDL's picker (`setup_ui::SystemDialog`) and the copy of the document into the title's directory: an app may not list the
  player's folders. A picker that does not open and a copy that fails are said on the page (`Session::refuse`).
- A wrong or changed disc stays the validator's refusal (`FirstRunSetup::judge`).
- `vendor/setup-ui`, `build.toml` and `build.lock` are at a79e61a: closing the window is no choice, and the next one opens in the last folder.
- `agent_environment` (`tools/port/launch_environment.py`) sets `SDL_FILE_DIALOG_DRIVER=none`. SDL reads it on Linux only; on every
  system a run with a hidden window never opens the page's question (`FirstRunSetup::show`).
- The log channel `setup` (`PSXPORT_DEBUG=setup`) tells what the question does.
- Each title takes it with its next release; none is released for it alone, and none has anything to change.

## Seen

2026-12-25, Tomba! 2 in a headless gamescope, started with a disc it cannot play, gamepad events only:

- `SDL_FILE_DIALOG_DRIVER=none`: the page shows the list; giving up returns to the page, a wrong file is refused in red, and the right
  disc found through a folder starts the game.
- A stand-in for `zenity`: a second press while it is open does nothing; closing it returns to the page; a wrong file is refused;
  the right disc starts the game.
- The source compiles for Windows and Android.

## Not seen yet

On Windows, on macOS, on Android and with the real Linux portal. Wine shows the Windows side as far as it goes.

2026-12-29: setup-ui 38dcec3 is pinned. On Windows its fallback list goes up from a drive's root to the list of drives (`ChooserText::drives`).
Look at it under Wine with the next release's package; until then not seen here.
