---
id: 344
title: Every title's main menu offers Quit
status: planned
state_items: []
tags: [menu, user-request]
created: 2026-12-31
---

# Every title's main menu offers Quit

Asked for 2026-12-31. A PC game is closed from its main menu; so far only the port's own menu does it.

- A row of the title's own menu, in its look, last in the list, reached by pad, keyboard, mouse and touch as the other rows are.
- It calls `HostInput::requestQuit`, as the port menu's Quit does, after any autosave being written.
- Each title is checked first: where its main menu is, whether the list has room at widescreen, whether it has a row like it already.
- Each goes out with that title's next release.

| title | state |
|---|---|
| Toy Story 2 | done 2026-12-31 (psx-toy-story-2 plan 0116) |
| the others | not looked at |
