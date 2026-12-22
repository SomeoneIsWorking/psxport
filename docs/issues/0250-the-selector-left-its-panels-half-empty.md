---
id: 0250
title: The selector left its panels half empty and opened on the first title
status: resolved
symptom: covers small in the middle of their panels, dark tile around them; the first title selected on every start
state_items: []
tags: [selector, picker]
created: 2026-12-22
updated: 2026-12-22
---

Report `20261220-205906` (Tomba!, a 2940x1846 window): each title's picture should cover its whole panel, and the
title played last should be the one selected when the program starts.

## Cause

- Every panel drew its art at the largest whole scale at which all of it *fits* a selected panel's clear width. In
  that window a 320x240 title screen came out 1280 wide in a panel about 1900 wide and 1846 high.
- `ProductHost::runSelector` always started on panel 0.

## Fix

- Art with no transparent pixel is a full picture (`PanelArt::fillsPanel`): it is drawn at the smallest whole scale
  that covers a selected panel, and the seams cut it. A wordmark (Spyro) is still shown whole.
- Covering a 0.64 panel would cut the sides off a 4:3 title in a window that is not wide, so the selected panel
  widens to its picture, leaving each other panel at least a fifth of the width (`PickerLayout::widenSelectedTo`).
- `last_title` in the product's settings file holds the title last picked; the selector opens on it.

Shown on psx-tomba, hidden, in windows of 2940x1846, 3840x2160 and 3440x1440: both titles fill their panels selected and
unselected, the picked picture grows to the whole window, and after a pick the next start opens on that title. Spyro's
wordmarks keep the old rule and were not run.
