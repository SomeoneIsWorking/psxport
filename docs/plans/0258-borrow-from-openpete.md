---
id: 0258
title: Features OpenPete has that every title could use
status: planned
created: 2026-12-22
---

# Features OpenPete has that every title could use

The user (2026-12-22): OpenPete is really open now and useful things can be borrowed; most of them are not specific to
Spyro and belong here. `github.com/tyscorp/openpete`, MIT, looked at on 2026-12-21's `master`: its documentation and
file list, not a run. Its own code may be copied with its notice; its `third_party/` keeps its own terms.

- Rates above 60: plan 0257.
- Runahead: computes a frame ahead of the one shown, taking back the delay interpolation adds. It needs a machine
  state saved and restored every frame, as online play does (0239).
- Rewind and save states for the player. States exist (S023), as a developer command.
- Controller vibration: `core/input/rumble_response.c` maps the PlayStation's two motors to a modern pad.
- Music and sound packs, next to the visual packs.
- A game's own cheats as menu options; each title supplies its codes.
- The PlayStation look as options: wobble, affine textures, dither, low resolution.
- Display choices: which monitor, which graphics card, variable refresh.

Spyro's own part (level detail, fog, portals, water, co-op) is psx-spyro plan 0275.
