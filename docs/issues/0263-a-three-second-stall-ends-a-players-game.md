---
id: "0263"
title: A stall of three seconds ends a player's game
status: resolved
symptom: the program closes by itself while a slow machine loads
state_items: []
tags: [host, windows]
created: 2026-12-22
updated: 2026-12-23
---

The frame watchdog ended any run that showed no new picture for 3 seconds. That suits a hidden tool run; for a player a
slow disc, a virus scan or a busy machine is enough to reach it. Seen under Wine on a loaded PC: the released Spyro 2
(v0.2.2) and Spider-Man 1 (v0.2.1) ended with status 134 ("STUCK") while loading.

Fix: `watchdog_seconds` is 30 in a shown window and 3 in a hidden run, unless `PSXPORT_WATCHDOG` says otherwise.

Shown on 2026-12-22 on the same loaded PC: the same released Windows files with `PSXPORT_WATCHDOG=30` pass those loads
and reach play (Spyro 2 in Glimmer, Spider-Man 1 on its first level, Crash Team Racing in a race).
