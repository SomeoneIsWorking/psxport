---
id: 268
title: Pad prompt letters differ in size and width
status: resolved
symptom: in a game's own prompts RT is squashed flat, LB and RB are tall and narrow, and no two buttons' letters match
tags: [prompts, outline-fonts]
created: 2026-12-23
updated: 2026-12-23
---

# 0268 — Pad prompt letters differ in size and width

Reported by the user (2026-12-23) from Mega Man X4's BUTTON CONFIG page with an Xbox pad (psx-mega-man-x4 issue 0083).

A prompt's button was PromptFont's glyph stretched, each axis on its own, over the ink of the bitmap button it replaces.
PromptFont draws LB 2.65 times as wide as tall and RT 1.65 times as tall as wide; X4's L and R bitmaps are 14 by 12
texels. So LB lost half its width and RT half its height. A keyboard key also took its height from the one bitmap under it.

## Fix

`present/outline_text` draws a button with letters itself: a disc, a bumper or a trigger (`GlyphSet::padLabel`) with its
letters in the keycaps' face, all sized from one height, that of the font's bitmap face buttons. A button without
letters keeps PromptFont's outline at its own proportions, and a keycap takes the same height. Capitals are a whole
number of texels high and stand on a texel row, so their bars stay whole at internal resolution 1x. The shapes
are laid out in screen proportions from the display's width, so a disc is round in a 512-column mode (Spyro 3) too. A
shadowed button's shadow is its whole body's, so the letters are cut out in one dark piece (Tomba! 2's dialogue). The
colours stay as they were, and so does a bitmap button under a PlayStation pad (`padArt`).
