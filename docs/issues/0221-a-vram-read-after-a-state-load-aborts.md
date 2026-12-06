---
id: 0221
title: A VRAM read after a state load aborts
status: resolved
created: 2026-12-06
---

# 0221 — A VRAM read after a state load aborts

`bench.py check` crashes psxtest_port in the `state` scene on main eb35e961, reported by the licence lane. The
other seven scenes differ in 0 pixels. After `state load` the scene's next frame sends GP0(C0). The read port resolves
drawn VRAM through `RenderState::resolve`, which logs `[vram:error] 96x16 at 512,384 read drawn pixels before the
record image holds record 30` and aborts.

Cause: a state load hands the record rasterizer its records with `RecordRasterizer::restore`, which only marks them
pending. `show()` draws them at the next present. A VRAM read that comes first finds the image not holding the
sealed record. The testprog-scenes landing added the first scene that reads VRAM between a load and a present.

Fix: `RenderState::resolve` has the rasterizer draw the pending records first
(`RecordRasterizer::redrawRestored(cmd, scale, view)`, the step `show()` takes), under the view the next present
would use (`RenderState::recordView`).

Resolved 2026-12-06 on the Ally: `bench.py check` passes all eight scenes, `state` included (0 of 816 pixels differ,
presents after the load equal the unbroken run). The Tomba town and open-water states and the Spyro 3 boot stay
byte-identical to main over two runs each.
