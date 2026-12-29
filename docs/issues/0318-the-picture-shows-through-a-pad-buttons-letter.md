---
id: 0318
title: The picture shows through a pad button's letter
status: resolved
symptom: the A of a button prompt is hard to read over a busy picture; on Toy Story 2's message boxes it looks like a P
state_items: []
tags: [prompts]
created: 2026-12-29
updated: 2026-12-29
---

Cause: a pad button's letters are holes in its body. Behind a font with a shadow the shadow fills them; without one the picture
does, on Toy Story 2's message boxes the edge of the box.

Fix: a button without a shadow has a dark backing of its body's shape (`OutlineText` `badge`, `record.frag` `outlineTexel`).
