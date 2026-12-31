---
id: 0338
title: On Android a killed game resumes where the player left it
status: planned
created: 2026-12-31
---

# 0338: On Android a killed game resumes where the player left it

The user on 2026-12-31, for every mobile port: a game that Android kills in the background comes back where the player left it, as if it had
only been away. The rule and its check are re-harness `android`, last points. It comes to every title with its Android version (plan 0316).

## There

`psx::state::QuickSave` (plan 0288) keeps and loads a whole machine state at a field boundary, beside the player's own saves.

## Design

- One framework owner writes a "left here" state, a slot of its own: never the card, a quick save or an autosave. It uses `QuickSave`'s
  state and checks, not a copy of them.
- When: Android tells only the event watch (`SDL_EVENT_WILL_ENTER_BACKGROUND`) and may kill at any time after it returns. The state can be
  taken only at a field boundary, so the watch waits, for a bounded time, until the guest thread has reached one and the file is on disk
  (a new file renamed over the old one).
- Where no state resumes (the host's movie player, a card write under way): the last moment that did is kept, so the file is also written
  at intervals or before a movie starts. To settle: how often, and what it costs.
- It holds the title, the disc and the version that wrote it. A file that cannot be read is dropped and the game starts as usual.
- The next start loads it before the title selection and opens the picked title there. "Quit" in the menu clears it, and so does the
  player leaving a title for the selection.
- Sound stops at once on leaving and comes back on return.

## Check

On a device: leave with Home, `adb shell am kill <package>`, open it from the launcher; in a level, in a menu, in a movie and while the game
saves.
