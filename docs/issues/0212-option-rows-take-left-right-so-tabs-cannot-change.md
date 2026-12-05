---
id: 0212
title: Option rows take Left/Right, so a pane of them cannot change tab
status: resolved
created: 2026-12-01
updated: 2026-12-05
---

# 0212 — Option rows take Left/Right, so a pane of them cannot change tab

Status: fixed 2026-12-01 (A starts editing a row; only the edited row takes Left/Right). Owner: `runtime/ui/menu_document.cpp`
`MenuDocument::step_sideways`.

## Reported
"PSX also has a problem like that but more severe, tab switch and left/right switch bound to same inputs so you
can't change tabs if only options are switch ones"

The rule the user wants, shared with openSU: an option or slider row takes Left/Right only after it is activated
with A; otherwise Left/Right navigate.

## Cause
`step_sideways` gives Left/Right to the focused row whenever it has parts (`MenuRow::move`) or steps with arrows
(`steps_with_arrows`), and changes tab only when neither applies, so a pane whose rows all take arrows never reaches
the tab bar.
