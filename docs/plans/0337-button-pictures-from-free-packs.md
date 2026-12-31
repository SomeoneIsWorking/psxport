---
id: 0337
title: Button pictures from freely licensed packs
status: in-progress
created: 2026-12-31
---

# 0337: Button pictures from freely licensed packs

The user on 2026-12-31, for every port: by default the button pictures are ones drawn by people, from freely licensed packs; the ones made
for the ports stay as a choice. The rule is re-harness `game-port-structure`, "Button pictures". It goes out with each title's next release.

## Design

- Kenney's Input Prompts (CC0) by default, Zacksly's Button Icons and Controls (CC BY 3.0, controllers only) and "Outlined" (PromptFont's glyphs and port-assets' keycap) as the choices: `Button Art` on the
  Controls page of every title, at once, one for all titles, left alone by the presets (`psx::input::PromptArt`).
- `tools/prompt_font.py` makes one font of port-assets' `kenney-*` and `zacksly-*` sets, so the menus (RmlUi) and the game's prompts (`OutlineText`) draw
  the same pictures at any size. The pictures are not changed. Where a picture has a red part (a d-pad's lit arm, a mouse button), that is a
  second glyph.
- In the game the marks cut out of a picture are dark, as on the outlined buttons, so they read on any ground. A white picture keeps
  its own white there: the game's letter ink is a dull grey in some boxes. In the menu a key is larger than a pad button, or the word on
  Enter and Esc cannot be read.
- A key the packs lack keeps its cap. A Steam Deck answers as an Xbox pad and shows those pictures.
- Not touched: the game's own PlayStation pictures under a PlayStation controller, the touch buttons' pictures, and Tekken 3's own clusters
  under touch.

Seen in Tomba! 2 on the Ally (2026-12-31): the port's menu with the three choices under an Xbox, a PlayStation and a Nintendo pad and the
keyboard, the village sign's prompt, and a dialogue's key.

## Left

- Shipped with: Spyro v0.5.1, Tomba! v0.4.6 (the user's copies set to Outlined).
- With each title's next release: the credits in its README: "Button pictures by Kenney (www.kenney.nl)" and, required by its
  licence, "Button Icons and Controls by Zacksly (CC BY 3.0, https://zacksly.itch.io), made into a font".
- The user's own copies are to be set to Outlined when they get a build with this.
