---
id: 0328
title: A game routine that a native part calls ends the program when it runs longer than one field
status: resolved
symptom: '"required a completed guest call, but execution exited as budget-exhausted", then the program closes; Spider-Man at Doc Ock''s defeat'
state_items: []
tags: [crash, cpu]
created: 2026-12-30
updated: 2026-12-30
---

# 0328: A nested game call longer than a field

`callGuestNow`, `callOriginalToReturn` and `dispatchGuestToReturn` gave the called game code one display field of guest time and aborted when it needed more.
Most titles use them, over a hundred sites. A routine that is nearly always short (a pose fetch) can unpack or load something once and take
several fields, so the crash comes rarely and far into a game (psx-spider-man 0077).

Fix: `finishGuestCall` (`cpu/native_dispatch.cpp`) runs the call on for the turns it still needs, up to 64, for all three. A call that ends
any other way, or makes no progress, still aborts with its name.

Shown on Tomba! 2 with a build that cut every such call after 3,000 cycles: 7,739 calls went on over 2 to 5 turns through a new game, five
places and the pause menu, and all looked right.
