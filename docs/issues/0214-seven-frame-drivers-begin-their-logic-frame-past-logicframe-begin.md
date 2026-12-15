---
id: 0214
title: Seven frame drivers begin their logic frame past LogicFrame::begin
status: open
created: 2026-12-02
updated: 2026-12-05
---

# 0214 — Seven frame drivers begin their logic frame past LogicFrame::begin

Found 2026-12-02 (Fedora) while wiring plan 0259's steady vertices: `psx::frame::LogicFrame::begin` is the framework's
per-logic-frame entry (timing, OT spans, pad), and Spyro 1 and Spyro's boot driver, Tomba 2, CTR, Tekken 3, Toy Story 2
and Vagrant Story repeat parts of it inline (`otAttr.beginLogicFrame`, `timing.logicFrame`, `pad.serviceFrame`) in
their own order. Anything added to the entry misses those titles, so steady vertices latched at the presenter's
commit instead. Each driver should call the entry, with the entry taking the order the titles need (Tomba 2 begins
its OT spans after its commit).

## Session transcripts (2026-12-05)
Transcripts: recorded 2026-12-02 in `f5c4ff41` with steady vertices wired at the commit point instead; no session has moved the seven drivers onto `LogicFrame::begin`.

Vagrant Story calls the entry since psx-vagrant-story 391866f (2026-12-16); six drivers remain.
