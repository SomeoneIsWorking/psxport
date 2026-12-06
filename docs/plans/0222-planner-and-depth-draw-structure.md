---
id: 0222
title: Planner and depth-draw structure
status: planned
created: 2026-12-06
---

# 0222 — Planner and depth-draw structure

After psx-tomba plan 0074 units 7 and 8 the Tomba! 2 town spends about 42 Minsn per logic frame on the render
thread, most of it in `RecordPlanner::plan`. It runs twice per logic frame (real present and in-between) over about
3,500 shapes. The cost is spread thin (`addTriangle` body ~10%, `commit` bookkeeping ~9%, encode ~5% from ~630
draws/620 binds per present), so per-instruction trimming is done. Every step keeps presents byte-identical over two
runs on the Tomba town and open water and the Spyro 3 boot. The design comes from a Fable review (2026-12-06); its
savings are estimates until step 1 counts them.

1. **Count first.** On the town, read depth groups, ops and shapes (`record_plan` in `Builder::finish`), draws and
   binds (perf meter), and add one candidates-per-`meets` counter. Also check whether an in-between whose replay
   captured the same words as its real frame is still planned and drawn (`FramePresenter`, `replay_frame.cpp`); if
   so, a standing camera pays a whole plan for nothing, and skipping it comes first.
   *Counted 2026-12-06 (Ally, ires 8, `PSXPORT_DEBUG=record_plan`; the line now carries each grid's queries and
   candidates).* A town plan: ~3,500 ops, ~3,430 shapes, 2–3 batches, 69 depth groups; the group grid ~810 queries
   with ~4,000 candidates (5 a query), the unseen grid ~810 with ~9,800 (12 a query); 631 draws and 623 binds a
   present. Open water: ~1,830 ops, ~2,000 shapes, 1–2 batches, 36 groups, 280 queries/970 candidates and 730/10,300.
   No in-between drew as its record: `[replay] run-end` counts those assembled with their record's entries and
   windows, and found 0 of 196 on the town, 0 of 196 on the water and 0 of 821 on the Spyro 3 boot, so nothing is
   skipped. Twelve candidates a query leave the grid's cell size as it is.
2. **Deferred group marks** (`record_rasterizer.cpp:drawShapes`, `makePipelines`). Draw a group's test runs, then one
   `groupMark` over each contiguous stretch; flush pending marks before a sync, at pass end and before an `Object`
   or `Model` run. Exact: a group's members share no sample, and untested `slot` runs touch neither depth nor stencil.
   *Done 2026-12-06.* Every set's `groupMark` is the same pipeline, so one is bound for all marks. Town: binds 623 to
   527 a present (draws 631, the same: a group is mostly one run), `cpu render-thread` 8,364–8,369 to 8,061 Minsn over
   200 logic frames (−3.6%), `cpu all-threads` 22,492–22,509 to 22,206. Open water binds 177 to 165, Spyro 3 boot 243
   to 239, both CPU within spread. Presents byte-identical over two runs each against main; `bench.py check` 0.
3. **One placed store per plane with lazy grids** (`record_raster_regions.h:PlacedTriangles`, `commit`,
   `depthGroup`, `closeBatch`). `unseen_` and `grouped_` become index ranges over it; a shape is placed on the
   sub-pixel grid only when a query's bounds reach it; cells sized to the triangles. Exact: same predicate
   (`interiorsMeet`), same member set.
   *Tried 2026-12-06, not landed.* Built twice: one store of placements with index ranges for the unseen and group
   sets, placing lazily, presents byte-identical both times. Each cost more than the step 2 sets it replaced, over
   200 logic frames: the town `cpu render-thread` 8,095–8,100 Minsn rose to 8,262–8,268, the open water 4,102 to
   4,281, the Spyro 3 boot within spread. Lazy placement halved `place` (1,086 to 462 samples of 200,000
   instructions on the town), but the set walking the whole store for bounds and grid entries, the per-shape
   tested flag and the store's indirection cost more than that. The step 2 sets stay. The cell size stays: twelve
   candidates a query.
4. **One commit per polygon; `DepthPlane` ops out of the buffer** (`addPolygon`, `addTriangle`, `commit`,
   `record.vert`, `record.frag`, `tools/gen_gpu_shaders.py`, `record_rasterizer.cpp:depthRun`). The bin moves to
   `RecordShape::param`, the run number to a CPU array. The two triangles are tested against each other and the
   quad's reads against its writes, falling back to two commits when either hits.
   *Done 2026-12-06,* over the step 2 sets. The CPU keeps each triangle's plane (`depthPlane`) and writes its bin
   into `param` and its nearer into `depths[3]`; group and model run numbers live in `RecordRasterPlan::depthRuns`
   by op. A town plan falls from ~3,500 ops to ~2,100 (group queries ~820 to ~630, candidates ~4,000 to ~3,400), the
   open water from ~1,830 to ~1,340; draws 631 to 623 and binds 527 to 519 a present on the town, draws 179 to 177
   on the water. `cpu render-thread` 8,095–8,100 to 8,080 Minsn on the town, 4,102 to 4,099 on the water (the two
   step 4 runs agree within 0.1, step 2's within 6), the Spyro 3 boot within spread; `cpu all-threads` 21,579–21,584
   to 21,564. No divide changed, so the meter shows the whole CPU gain; the GPU no longer reads a `DepthPlane` op
   per mark pixel, which the instruction meter cannot see. Presents byte-identical over two runs each against main;
   `bench.py check` 0. After 2–4 `addTriangle`'s body is still the largest owner (about 5% of the process's
   instructions on the town in the step 2 profile, six times `commit`), so step 5's condition holds. Step 6 is not
   counted here.
5. **Batched setup kernel**, only if 2–4 leave `addTriangle`'s body the largest owner: same IEEE operations in the
   same order, no FMA contraction.
6. **Full-width canvas** (drawing once and copying the interior back, removing edge fans and two of three clips) is an
   experiment judged only by two-run identity; hardware interpolation across unclipped triangles may differ in the
   last bits.
7. **Per-pixel setup on the GPU** (`addTriangle`, `placeTriangle`, `record.vert`, `record.frag`). After steps 2–4,
   `addTriangle`'s own body was the largest owner in the Tomba! 2 pump area: 12.3% of the process's instructions on
   the normal-flag build, about 14 Minsn per logic frame, ~1,450 a triangle. It goes to the GPU, which computes each
   triangle's gradients, perspective weights and clip handling. The CPU keeps every decision that orders or groups:
   depth groups, `meets` and bounds are the same predicate on the same inputs, so draw order and grouping do not
   change. Coordinator decision, 2026-12-06: byte identity with the CPU-double planner is not required for this step.
   It is judged by two-run identity of the same binary, plus crops of the Tomba! 2 town, open water and pump area and
   the Spyro 3 boot at 3840x2160 against main. Those crops may differ in the last bits only: no cracks, seams,
   z-fighting or shifted texels. No port run is a trusted reference.
   *Not built, 2026-12-06.* Fable's design (keep the integer setup, the clip and the positions on the CPU; evaluate the
   affine planes per pixel in the fragment shader in 20.12 integers; perspective weights in the vertex shader;
   `RecordShape` stays 128 bytes) leaves the integer `gradient` and `TriangleSetup` on the CPU. `textureReads` needs
   them, and it closes batches. Only the double planes and `placeTriangle`'s per-corner work could move. An
   `instructions:u` annotation of `addTriangle` on the pump area puts lines 1408-1414 at about 9% of its samples and
   `placeTriangle`'s corner math (938-964) at about 6.5%. The slope divides (1405-1406) are another 5% that stays.
   That makes the ceiling about 2 Minsn per logic frame, under the quarter of the body the design set as its condition.

Rejected: reusing the real frame's plan for the in-between (every `commit` decision depends on vertex placement);
depth levels in place of greedy groups (queries lose their early exit); a one-pass depth test (needs ordered in-pass
reads RADV and NVIDIA lack). Divides are judged in cycles, since the instruction meter cannot see them.
