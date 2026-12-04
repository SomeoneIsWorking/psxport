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

Around that, every guest and native store is booked four ways (vertex places, owner ledger, packet attribution,
executable-write notification) whether or not anything reads the bookkeeping. Issue 0194 measured these in October
and left them as design; this plan removes them.

## What goes, in order

1. **The planner's CPU walk.** Batches, syncs and reads stay exact without a per-row walk: a conflict needs a read
   rect to meet a pixel written earlier in the batch, which bounding rects over-approximate safely (an extra split
   shows the same picture). Depth groups are the one consumer that needs exact coverage (a group's polygons cover
   no native pixel twice, so a group tests in one draw and writes in the next); bounding rects would end a group at
   every shared edge. Their replacement is decided first, from `record_rasterizer.cpp`'s depth runs: either the
   GPU's stencil keeps a polygon from testing against its own group, or the group test becomes exact edge
   functions between triangles whose bounds meet, with no rows walked.
2. **Beetle on the draw path.** The record is the one decoder of GP0. Device VRAM is still exact for CPU reads
   (StoreImage, texture feedback, title reads): the deferred device rasterizes from record entries when a read
   needs pixels, instead of parsing every command as it arrives.
3. **Store bookkeeping nobody reads.** The owner ledger books only for a title whose presenter judges ownership
   (no replay frame); executable-write notification is a range test until a recompiled block exists over it;
   vertex places only while a draw is being recorded.
4. **The GTE through Beetle.** Our own GTE on `Core`'s registers, checked op by op against Beetle's.

Each step lands when the picture is unchanged (plans or presents compared across two runs of each build) on Tomba!
2 and Spyro, and the frame's instruction count falls by the layer's share.

## Check it

`PSXPORT_DEBUG=perf` on the Tomba! 2 town (`psx-tomba/scratch/i0092/stops/s2.state`) and the Spyro 3 boot: the
`[perf] cpu` lines per phase, and one paced real-time walk at the end.
