---
id: 0274
title: A Spyro 2 run crashed on exit in the present worker
status: open
symptom: exit code 139 as the game quits; the backtrace is PresentWorker::loop into RecordPlanner::plan
tags: present,exit,crash
created: 2026-12-23
updated: 2026-12-23
---

# 0274 — A Spyro 2 run crashed on exit in the present worker

Seen once on 2026-12-23, on the Ally, in a windowless run. The present worker was still planning a frame after the
game it reads had been torn down, so the worker is not joined before its inputs go.
