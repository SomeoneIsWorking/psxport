---
id: 0304
title: Going back to the title selector ended the program
status: resolved
symptom: '"Choose another game" (Return to Title Selection) closes the program and no selector comes up'
tags: [selector, crash]
created: 2026-12-25
updated: 2026-12-25
---

# 0304 — Going back to the title selector ended the program

Reported by Pao-8000 for Crash v0.3.8 on Windows (psx-crash GitHub 1); the same on Linux, in every collection with live title
screens in its selector (0253).

**Cause.** `PickerPanels::close()` ran when the player picked a game and again as the selector was destroyed after that game ended. The
second run showed each panel's kept picture through the services the first had already let go, a null pointer.

**Fix.** A closed `PickerPanels` stays closed: `close()` returns when nothing is open.
