---
id: 0246
title: A title's data window is not in the save state
status: resolved
created: 2026-12-22
updated: 2026-12-25
symptom: a save state of a title that keeps guest-visible data in Core::mapTitleData's window aborts or draws wrong after a load
state_items: [S023]
---

# 0246 — A title's data window is not in the save state

Found by the C-12 report pass. `Core::mapTitleData` maps a window a title fills and guest addresses point into, but the
machine state (S023) has no section for it. C-12 keeps its long ordering table there, so 11 of 12 of its bug-report
states aborted on load.

C-12 rebuilds the table empty after a load, which costs one frame's drawing and also covers states already saved.

## Fixed
Cause: no section held the window. A title that maps it as `Core::TitleData::Saved` now has it in the section `title.data`; a state
without one still opens and leaves the window as the title made it. It is a choice because Tomba! 1 and 2 keep host records of what their
windows hold and rebuild them. C-12 uses it.
