---
id: 0322
title: A letter shows the blocky bitmap for a frame the first time it is drawn
status: resolved
symptom: in text that types itself out, letters flash blocky once
state_items: []
tags: [prompts]
created: 2026-12-29
updated: 2026-12-29
---

Cause: a glyph's field was asked of the worker thread by the frame that first drew the glyph, and landed at a later sealed
frame (`OutlineText`).

Fix: the fields are drawn ahead. A font's page is looked at every 15 sealed frames until a frame draws the font; once it
stands still, every glyph the title names is asked behind those on screen, on the worker, and the fields land in the atlas
together. Another pad's buttons are drawn ahead the same way. Drawn fields are kept for the run, so a title that changes its
fonts and changes them back finds them. A letter drawn within the second or so the worker needs still shows its bitmap.

Seen 2026-12-29 (Tomba! 2, new game, hidden, 1080p sink, in-betweens on), in pictures sampled every other present: the
narration's first lines and three stretches of dialogue typing itself out show no bitmap letter. Not every letter's first
present was looked at.
