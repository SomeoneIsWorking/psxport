---
id: 0311
title: Presets in the options, Vanilla and Revamped, in every title
status: planned
created: 2026-12-26
---

# 0311: Presets in the options

A player suggested it (psx-toy-story-2 GitHub issue 10) and the user wants it for all their games (2026-12-26): one preset that makes
the game as the console played it, one with the developer's tested settings, and room for more.

- **Vanilla**: everything that changes the picture, speed, controls or rules is the original console's.
- **Revamped**: the project's tested defaults.
- **Custom** is shown once a single option is changed afterwards.
- Choosing one shows what changes before it applies, and takes effect at once where the options do.
- Key bindings, volumes, language, window and folder choices and saves are left alone.
- An option's vanilla value stands where the option is declared; a test fails when one has none.

Not started (2026-12-27). It follows 0310.

## Order

1. psxport and two titles, Toy Story 2 and one more. The user sees frames of the choice in both before any other title gets it.
2. After the user's yes, every other title on psxport.
3. The user's games that do not use psxport are only listed in re-harness, each with what it would need.

## Notes for the build

- Each option is a `psx::config::Var` (`docs/config.md`), so its vanilla value stands beside its default there, and the test walks the registered
  ones. An option a preset leaves alone (keys, volumes, language, window, folders, saves) says so in the same place.
- Titles add options of their own (`TitleSettings`); the same rule and test cover them.
- The preset shown is worked out from the values, never stored, so a settings file of an older release reads as Custom, Vanilla or Revamped by
  itself.
- Revamped also turns on extras a title has, off in Vanilla: the box counter in Crash 1 and 2 (psx-crash plan 0083) is one.
