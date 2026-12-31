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

- It builds on `shared/game-suspend`, a library for every port (user, 2026-12-31), github.com/SomeoneIsWorking/game-suspend, made by the opensu session: the state file with its
  versions, compression and safe replacement, the start that goes on from it, clearing it on quit, Android's leave and openSU's link. None
  of that is written here.
- psxport gives it, once for all titles: the console's state and its own native parts, through `QuickSave`'s state and checks, not a copy of
  them; whether a state taken now would resume; the title and disc it belongs to; and a start that opens that title at once, past the title
  selection and the logos. The slot is never the card, a quick save or an autosave.
- Leaving a title for the selection clears the state, as quitting does.
- The exact moment: no menu, fade or lost field between the last picture before and the first one after. To settle: the port's own menu if
  it was open.
- A state does not hold the host's movie player or a card write under way. psxport hands the library a state just before either begins; a
  leave during it, which Android does not put off, resumes from that one: the movie starts again, and the save is made again.
- **Android**: only the event watch hears of the leave (`SDL_EVENT_WILL_ENTER_BACKGROUND`), and SDL calls it from the event pump, which is
  the game's own thread here and may be in the middle of a present. So the watch only calls `askLeave`; the frame goes on to its field
  boundary, `service` takes the state there, and `endLeave` follows before the next pump, which blocks until the player is back. Not tried
  on a device: whether Android lets the game run on that long after the pause, and whether a present must be left out of it. Sound stops at
  once on leaving and comes back on return.
- The library (settled at its a3290b2): `writer` is the name of the state format, since our sections carry versions of their own, and the disc
  is a fact its check compares. `unavailable` is set while the host's movie player or the port's menu keeps the field boundary from being
  reached. A state is 5 to 7 MB before it is packed.

## Steps

1. psxport's half of it on the PC, with a control command each for leaving and resuming.
2. openSU's Suspend game, with plan 0324.
3. Android's leave, with plan 0316.

## Check

- PC: `tools.port_check --suspend` in the opensu repo, with settings and saves of its own.
- Android, on a device: leave with Home, `adb shell am kill <package>`, open it from the launcher.
- Both in a level, in a menu, in a movie and while the game saves.
