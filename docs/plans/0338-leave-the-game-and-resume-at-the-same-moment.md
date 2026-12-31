---
id: 0338
title: Leave the game and resume at the same moment
status: planned
created: 2026-12-31
---

# 0338: Leave the game and resume at the same moment

The user on 2026-12-31, two wishes that are one feature: a mobile game that Android kills in the background comes back where the player left
it, and openSU's Suspend game closes a port and later starts it again from there. The aim is the exact moment. It is worth having on the PC
first, through openSU, before any Android version (plan 0316). Rules and checks: re-harness `android`, last points; opensu
`sdk/port/README.md`, item 8.

## There

`psx::state::QuickSave` (plan 0288) keeps and loads a whole machine state at a field boundary, beside the player's own saves.

## Design

- One framework owner writes and reads the "left here" state. It is a slot of its own: never the card, a quick save or an autosave. It uses
  `QuickSave`'s state and checks, not a copy of them. Android's leave and openSU both call it and hold no state of their own.
- It holds the title, the disc and the version that wrote it, and is a new file renamed over the old one. A file that cannot be read is
  dropped and the game starts as usual.
- A start that resumes opens that title at once, past the title selection and the logos. A resumed file is used up, "Quit" clears it, and so
  does leaving a title for the selection.
- The exact moment: no menu, fade or lost field between the last picture before and the first one after. To settle: what a state does not
  hold (the host's movie player, a card write under way), and how the moment is still met there; the port's own menu if it was open.
- **openSU** (needs plan 0324's connection): `suspend` writes the state and the port closes once `poll()` has returned; `resume` comes in the
  first `poll()` of the next start; `saves().suspend` is set only while a state would resume.
- **Android**: only the event watch hears of the leave (`SDL_EVENT_WILL_ENTER_BACKGROUND`), and the kill may come any time after it returns.
  So the watch waits, for a bounded time, until the guest thread is at a field boundary and the file is on disk. Sound stops at once on
  leaving and comes back on return.

## Steps

1. The owner, on the PC, with a control command for each half.
2. openSU's `suspend` and `resume`, with plan 0324.
3. Android's leave, with plan 0316.

## Check

- PC: `tools.port_check --suspend` in the opensu repo, with settings and saves of its own.
- Android, on a device: leave with Home, `adb shell am kill <package>`, open it from the launcher.
- Both in a level, in a menu, in a movie and while the game saves.
