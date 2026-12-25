---
id: 296
title: No in-betweens while a HUD element with its own drawing area is moved to the side
status: resolved
symptom: Vagrant Story shows 30 pictures a second in 16:9 while its minimap is on screen
tags: interpolation,hud,widescreen
created: 2026-12-25
updated: 2026-12-25
---

# 0296 — No in-betweens while a HUD element is moved to the side

Found while filming Vagrant Story's trailer: every second frame was held as stale (up to 24666 of 97573 presents in one run). Since 20e2d658
(2026-12-24, 0270), so in Vagrant Story v0.4.0; C-12's visor panel goes the same way.

## Cause

A drawing area moved with its element to the picture's edge (`RecordDrawState::areaEdge`) lies past its buffer's last column, in the margin.
`drawBounds` therefore lets its columns reach through all of VRAM. With the picture drawn at x 0 to 319 that reached the other buffer, at
x 320, the one on screen. `FramePresenter::shownRecord` took it for a later write to the shown picture and refused the in-between.

## Fix

`entryWritesBuffer`: an area at the edge writes only the buffer its corners stand in.

Shown 2026-12-25 in Vagrant Story, 16:9, minimap on, at the same save point: before 4 of 811 intervals had an in-between, after it 22934 of
23708 logic frames, with 2 stale records from the arrival. The map looks the same. C-12 with the visor was not run. Players get it with the next release
of Vagrant Story (after v0.4.0).
