# 0219 — One picture per frame

User, 2026-12-04, Fedora, on Tomba! 2 (psx-tomba issue 0105): "What's upsetting is you are trying to tweak knobs
and remeasuring instead of working on the fundamental issue". Earlier the same day: "You can do whatever it takes
to solve these problems. Take all the time you need. Port the entire game if you need to."

## The fundamental issue

A PS1 frame costs the port about 235 Minsn of host work (Tomba! 2 town, fps60) while the guest's own code is under
5% of it. The picture is produced three times per frame, and again for every in-between:

1. Beetle's device parses every GP0 command into its deferral log (`ProcessFIFO`, UV adjust, tile maps), for VRAM
   the CPU might read later.
2. The record tap decodes the same words into a `FrameRecord`, and the `RecordPlanner` walks every triangle row by
   row at native scale on the CPU (`gpu.c`'s edge walk) to mark written, synced, grouped and read bitmaps.
3. The host GPU draws the record.


executable-write notification) whether or not anything reads the bookkeeping. Issue 0194 measured these in October
and left them as design; this plan removes them.

## What goes, in order

Tomba! 2's draw section is already native C++ (`EmitMemory` producers), yet each packet word it emits is stored into
guest RAM through `Core::bookStore` (vertex places, write journal, packet attribution, executable-write
notification), walked from the OT into `GpuDevice::gp0`, parsed by Beetle and decoded again by `Gp0RecordTap`; the
replay repeats it all under the journal. The order follows the cost.

1. **One emit path.** The title's primitive buffers become host memory (`EmitMemory` over `HostMemory`, with each
   vertex's place kept beside its word), so packet stores never reach `bookStore`; a replay's packets are dropped by
   scope rather than journaled. `gpu::decodePackets` becomes the one GP0 decoder for real frames as it already is for
   replays, and the tap's per-word device check goes. The device keeps the frame's words and feeds Beetle only when
   something needs its pixels (StoreImage, texture feedback, a resync upload), flushing at the seal otherwise.
   Invariants: the OT walker reads hosted packets; CLUTs come from the pending words or a flush; guest code that
   reads its packets sees the hosted words; no device reader ever sees a stale device.
2. **Depth groups without rows.** A group needs no member to need another's depth, which an exact integer test of
   the placed triangles' interiors decides (candidates from a coarse grid over their bounds); the same test serves
   `synced_`, and `written_` takes bounds. The native walk, its second `sortTriangle` and the sliver case go.
3. **Our own GTE** on `Core`'s registers, checked op by op against Beetle's.
4. **The record rasterizer on its own thread**, once the work it carries is the plan and encode alone.

Done: the owner ledger books only under the `owners` channel and the ownership verdict is gone (psxport e046f360).

Each step lands when the picture is unchanged (plans or presents compared across two runs of each build) on Tomba!
2 and Spyro, and the frame's instruction count falls by the layer's share.

## Check it

`PSXPORT_DEBUG=perf` on the Tomba! 2 town (`psx-tomba/scratch/i0092/stops/s2.state`) and the Spyro 3 boot: the
`[perf] cpu` lines per phase, and one paced real-time walk at the end.
