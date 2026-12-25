---
id: 0290
title: On a touch screen the games' prompts show a keyboard key
status: open
symptom: played by touch, a prompt drawn by the game shows the last keyboard or controller button, such as Enter
state_items:
tags: input, touch, ui
created: 2026-12-24
updated: 2026-12-25
---

# 0290: On a touch screen the games' prompts show a keyboard key

`GlyphSet` knows keyboard, Xbox, PlayStation and Nintendo; a finger does not change the family. Titles ask it for a button's glyph, so a
touch family there reaches every prompt: set by a finger on `TouchPad`, the glyph of a button is the icon of the first `TouchButton` that
presses it in the title's `TouchLayout`. The icons are port-assets pictures and not PromptFont glyphs, so `OutlineText` needs a way to draw
one in a prompt's place.

Looked at on 2026-12-25 and larger than a quick fix. In order:

1. `OutlineText` draws distance fields made from font outlines, and msdfgen is built without SVG. The icons (paths, strokes and circles)
   need a field made from a drawn picture, by the worker that makes the others.
2. `GlyphSet` gets a `Touch` family with one private codepoint per icon. `keyOf` then draws the icon on the cap tile that keys use.
3. A button no touch control presses falls back to its PlayStation picture.
4. Titles that ask for the family or a button's name need a touch case: Crash (`prompt_icons`, `play_controls`), Crash Team Racing
   (`prompt_words`), Tekken 3 (`prompt_icons`), Tomba! 2 (the items tab).

The icon set also lacks pictures the titles' own controls want, where another stands in for now: a flame, a roll, gas and brake
pedals, punch and kick (left and right), a throw, a race item, spin, laser, web, swing, zip, yank and dome.

## Pictures still missing

Dash and dash jump are drawn since 2026-12-25 ("dash", "dash_jump"). Missing: talk, all four directions in one,
mouse buttons. LT and RT are grey on black and hard to read on dark pictures.
