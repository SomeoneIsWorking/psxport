---
id: 0274
title: A Spyro 2 run crashed on exit in the present worker
status: resolved
symptom: exit code 139 as the game quits; the backtrace is PresentWorker::loop into RecordPlanner::plan
tags: present,exit,crash
created: 2026-12-23
updated: 2026-12-24
---

# 0274 — A Spyro 2 run crashed on exit in the present worker

Seen once on 2026-12-23, on the Ally, in a windowless run. The present worker was still planning a frame after the
game it reads had been torn down, so the worker is not joined before its inputs go.

Seen again on 2026-12-24 in a paced Crash 1 run, once in seventeen quits. `Game` holds `presentation` after `render_`, so it goes first, and
only `~RenderState` waited for the worker, which could still be planning a record that `presentation` owned. `~Game` now waits for the
worker before any member goes. The fault is too rare to be shown gone by a run; the order now leaves nothing to race.
