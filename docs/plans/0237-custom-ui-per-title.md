---
id: 0237
title: A custom UI for every title, replacing the Dusklight-derived menu
status: in-progress
created: 2026-12-21
---

# 0237 — A custom UI for every title, replacing the Dusklight-derived menu

Asked for 2026-12-21 (Fedora PC): the ports' UIs are poor. The overlay menu (`assets/rml/`, the
Display / Mods / Debug / Game / About tab layout) was modelled on Dusklight's RmlUi menu.
Dusklight's own UI is good, but the copy in the ports came out badly. Every title gets a new
custom UI instead.

The same request covers the non-PSX ports: X-Men Legends II (xmen2 plan 218), Little Fighter 2
(lf2 plan 137) and zelda3d-revamped (plan 65).

## Design

- The toolkit is not the problem: RmlUi can stay where it is used. What each game needs is a
  menu tailored to it and properly organized: settings grouped into submenus that open into their
  own pages, rather than long flat rows on a few tabs.
- Each title (`psx-spyro`, `psx-crash`, `psx-tekken-3`, ...) gets its own menu design that fits
  that game's look: its fonts, colours, frames and layout, designed fresh and not copied from
  Dusklight or another project.
- The framework keeps the behaviour and data (rows, settings, bindings, mods, debug pages:
  `runtime/ui/`); a title supplies its own documents and styles for them. The shared
  `assets/rml/` look stops being what players see.
- Generic art (button prompts, device icons) still comes from `port-assets`.
- Each design is shown as frames from the running port, one option per title; after two rejected
  options, a numbered sheet of choices.

## Progress

- 2026-12-22: the framework half: a title's own document, styles, fonts and pictures built into its product, pages that open
  from rows, a help line, and an error for any setting left out (`docs/ui-architecture.md` A title's own menu).
- Tomba! 2 is the first title (psx-tomba `assets/menu/`).

## Done when

Every shipped title shows its own menu in the running port, reached through its warp, and the
Dusklight-derived layout is gone from what players see.
