---
id: "0295"
title: A menu page whose key rows come first opened on a row near its bottom
status: resolved
symptom: Options, Controls opens scrolled to the end with Speed up selected
state_items: []
tags: [menu, controls]
created: 2026-12-25
updated: 2026-12-25
---

# 0295 — A menu page whose key rows come first opened on a row near its bottom

Seen in Tomba! 1 while filming its trailer; C-12 and Vagrant Story have the same page order.

Cause: `MenuPane` took its rows from RmlUi's `GetElementsByTagName`, which goes level by level, so the key rows inside `<div id="key_bindings">` came
after the rows beside that block, and "the first row" was the one below it.

Fix: `MenuPane` collects its rows from the top of the page to its bottom (`collect_rows`). Shown in Tomba! 1: the page opens on Up, and going down
passes every row in order.
