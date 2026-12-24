---
id: 0290
title: On a touch screen the games' prompts show a keyboard key
status: open
symptom: played by touch, a prompt drawn by the game shows the last keyboard or controller button, such as Enter
state_items:
tags: input, touch, ui
created: 2026-12-24
updated: 2026-12-24
---

# 0290: On a touch screen the games' prompts show a keyboard key

`GlyphSet` knows keyboard, Xbox, PlayStation and Nintendo; a finger does not change the family. Titles ask it for a button's glyph, so a
touch family there reaches every prompt: set by a finger on `TouchPad`, the glyph of a button is the icon of the first `TouchButton` that
presses it in the title's `TouchLayout`. The icons are port-assets pictures and not PromptFont glyphs, so `OutlineText` needs a way to draw
one in a prompt's place.

The icon set also lacks pictures the titles' own controls want, where another stands in for now: a flame, a roll, gas and brake
pedals, punch and kick (left and right), a throw, a race item, spin, laser, web, swing, zip, yank and dome.

## Pictures still missing

Dash (Tomba! 1/2 and Mega Man X4 show "turbo", two triangles, which reads as fast-forward), dash jump, talk, all four directions in one,
mouse buttons. LT and RT are grey on black and hard to read on dark pictures.
