---
id: "0320"
title: "The first title selection stays empty until every title screen is ready"
status: resolved
symptom: "no game art on the title selection the first time; plain tiles for ten seconds, longer on a slower PC"
state_items: []
tags: [picker, user-report]
created: 2026-12-29
updated: 2026-12-29
---

Seen on Crash v0.3.11's Windows package (psx-crash issue 0088): plain tiles for 10.3 s, of which 9 s wait for Warped.

- **Cause:** on a first start the scenes' pictures waited for each other without a limit, so the slowest title hid the
  two that were ready after 2 and 3 seconds. A player who picked within that time saw no picture, and the next start
  waited again, as the titles not yet reached had left no kept picture.
- **Fix:** they wait 3 seconds for each other, then each is shown as it comes (`PickerPanels::step`). While no picture
  is on the screen the scenes keep the larger share of each frame.
