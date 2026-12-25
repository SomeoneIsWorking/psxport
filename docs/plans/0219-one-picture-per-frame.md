---
id: 0219
title: One picture per frame
status: in-progress
created: 2026-12-04
updated: 2026-12-26
---

# 0219 — One picture per frame

User, 2026-12-04, Fedora, on Tomba! 2 (psx-tomba issue 0105): tweaking knobs and remeasuring is not working on
the fundamental problem. Earlier the same day: whatever it takes is in scope, with no time limit, up to porting
the entire game.

## The fundamental issue

A PS1 frame costs the port about 235 Minsn of host work (Tomba! 2 town, fps60) while the guest's own code is under
5% of it. The picture is produced three times per frame, and again for every in-between:

1. Beetle's device parses every GP0 command into its deferral log (`ProcessFIFO`, UV adjust, tile maps), for VRAM
   the CPU might read later.
2. The record tap decodes the same words into a `FrameRecord`, and the `RecordPlanner` walks every triangle row by
   row at native scale on the CPU (`gpu.c`'s edge walk) to mark written, synced, grouped and read bitmaps.
3. The host GPU draws the record.

Issue 0194 measured these in October and left them as design; this plan removes them.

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
   User, 2026-12-05, on Tomba! 2 (issue 0105): maybe the software rasterizer should go
   altogether (asked first whether Beetle's hardware renderer could replace it), then: the user is not the expert
   and this is not definitive. A direction to weigh on its cost and risk,
   not a decision. As weighed: Beetle's software rasterizer goes. The device's VRAM holds what the CPU side writes itself (uploads, fills, VRAM copies,
   all cheap), every draw goes to the host GPU only, and a guest or record read of drawn pixels (StoreImage, a CLUT
   or texture page drawn into) reads them back from the record rasterizer's native-scale target.
   The way there, each step checked by picture identity on the Tomba! 2 town and the Spyro 3 boot:
   1. Count what reads drawn pixels per frame: guest StoreImage (GP0 C0), settled draws (`gp0_record_tap.cpp`'s
      feedback uploads), CLUT rows on drawn pixels, resyncs and desyncs. The counts decide the rest.
   2. The tap owns gpu.c's CLUT cache: reload only when `(clut & 0x7FFF) | mode << 16` changes, invalidated by
      GP0(01), GP1(00) and power, kept across seals and in save states; checked against the device's while it runs.
   3. A `VramMirror` of what the CPU side writes (uploads, fills, copies of undrawn pixels) with a drawn bitmap,
      compared with Beetle on every read of undrawn pixels.
   4. Texture feedback as a snapshot sync of the host image instead of the device's settled pixels.
   5. Records always chain: no reseed from the device on `deviceAhead` or a desync.
   6. Read-back from the host image for StoreImage, drawn CLUTs and save states (new state format); Spyro 1's
      pause backdrop and Tomba! 2's greyscale pass checked by eye.
   7. Draw words stop reaching gpu.c; the deferral log, the probe and the per-word verify go.
   8. Our own GP1/GPUSTAT register file; Beetle's GPU moves to `tools/oracle`.
   Read-backs are the host image (undithered, at scale), not Beetle's pixels; a title whose logic reads drawn pixels
   sees that difference.

   Step 1, counted 2026-12-05 on the Ally (a temporary count in the tap, not kept): the Tomba! 2 town, 13 of the
   2026-12-02 bug-report states and the Spyro 3 boot show no StoreImage, no settled draw and no desync. Tomba! 2
   reads its CLUTs (about 550 reloads a frame) from a 64x240 block at x 768-831 that one textured sprite (GP0 65,
   not from a packet) draws on the first frame after a state load; read back once, those rows are about 60 CLUT
   reads on the next frame and none after. Tomba! 2 copies drawn pixels in VRAM once a frame (GP0 80), which stays
   on the GPU. Read-backs are rare enough: the steps go ahead.

   Steps 2 and 3, 2026-12-05: the tap's CLUT cache and `VramMirror`, each reload checked against the device and
   against the mirror where no draw wrote. Tomba! 2 town, three bug-report states and the Spyro 3 boot: presents
   identical to main over two runs each, no fault. Both checks run beside Beetle until step 7, so ot-submit rises by
   about 4 Minsn per logic frame for now (town 36.2 to 40.4). Steps 4 and 6 land together: both change the GPU
   state layout, and a layout change stops older states loading, so the Tomba! 2 check moves to boot and warp then.

   Step 5, 2026-12-05: every sealed record reaches the image. A record no present drew is applied at the next
   commit (`RenderState::catchUp`); the device's VRAM seeds the image only when it is made, after a state load and for
   the record a load interrupted; a scale change blits the image to the new scale; any other gap, a tap desync and a
   record past its storage are named faults; uploads split at a seal or cut short by GP1 record the pixels written.
   Before it, the town and the Spyro 3 boot already reseeded only at startup (2 and 1 times). Presents identical to
   main on the town, three bug-report states and the Spyro 3 boot (two runs each); Tomba! 2 from boot for 90 s and
   the Spyro 3 boot for 3000 frames: one seed, no catch-up, no fault; `setires 2` in the town carries the 8x image
   to 2x with no reseed and the picture intact.

   Steps 4 and 6, as designed (Fable consulted, 2026-12-05):
   - `VramMirror` becomes the native VRAM; `DeviceVram` stays the one reader, holding an object instead of free
     functions. A read of pixels the mirror marks drawn resolves them through `gpu::DrawnPixels` (declared in
     `gpu/`, implemented by `RenderState` over `RecordRasterizer::readNative`, handed to `GpuDevice` by `Game`), and
     the mirror keeps the answer and clears those bits, so a drawn rect is read back once until drawn again.
   - A rect the record in progress drew is rasterized from that record's prefix onto the `inBetween` plane (the
     `onImage` in-between case, scissored, no present) after a catch-up; the image, `before` and `applied_` stay as
     they are, so the record still applies whole. A read from inside a replayed section is a named fault.
   - The read-back value is sub-pixel (0,0) of each S x S block (`texelFetch(image, native * S)`), the scaled
     raster's only sample on gpu.c's own point, resolved by one pass into a 1024x512 target and downloaded.
   - GP0 C0 resolves its rect into the mirror and Beetle's VRAM before the first GPUREAD while Beetle answers it.
   - The machine state carries native VRAM resolved from the image at `applied_` (not the mirror, which already
     holds the record in progress's uploads, fills and copies) plus the carried records; a load seeds the mirror
     and `Gp0RecordTap::resume` replays the carried record's writes into it. `kGpuLayoutVersion` 11; older states
     stop loading.
   - Per-present full reads go: the Device path's `uploadDeviceVram` and device-picture shots read the image on the
     GPU, and `recordcheck` (image against device VRAM) moves to `tools/oracle` or goes.
   - With no image (render device off, or a load before its first show) a drawn read redraws the restored records
     on demand or faults by name; stale mirror words are never answered.
   - Done 2026-12-05 (6a-c): `ResolvedVram`, `DrawnPixels`, prefix reads on the in-between plane. Town and Spyro 3
     boot presents identical to main (two runs each); in normal play no host read lands on a drawn pixel. A
     `vramraw` dump of the town resolves all of VRAM: outside the display buffers it equals gpu.c's VRAM but for a
     palette row that cycled between the two dumps; the display buffers carry the port's glyphs and host sky.
     Picker art draws its raw sprites on the CPU (step 7).
   - Done 2026-12-05 (6d): the GPU section carries native VRAM read from the image (layout 12); a load seeds the
     mirror and the restored image from it, and the tap's resume replays the carried record's writes. Tomba! 2 town
     state saved and loaded: the town shows whole, no fault; boot presents identical to main (town, Spyro 3).
   - Step 4: `settleLast` and `TextureFeedback` go; a draw sampling pixels its own record drew reads the planner's
     snapshot sync.
     Done 2026-12-05, with the GPU state layout at 11.
   Step 7, done 2026-12-05: draw words stop at the tap; gpu.c gets every other word and a textured polygon's
   texpage as E1, and a GP0 C0 rect is resolved into its VRAM before GPUREAD. The probe's census and per-word
   verify, the tap's draw-state and CLUT checks, `BeetleVram` and `recordcheck` are gone; the CLUT cache is carried
   in save states (GPU layout 13). Picker art draws on the CPU (picture identical). Test program checked scenes read
   back through GPUREAD with 0 pixels differing; Tomba! 2 town boot and Spyro 3 boot presents identical to main (two
   runs each); a Tomba! 2 town state saved and loaded shows whole. Per logic frame: Tomba! 2 town "other" 34.1 to
   14.3 Minsn, Spyro 3 boot present 114.3 to 101.7. The deferral log in beetle-psx stays until step 8.
   Step 8, done 2026-12-05: gpu.c is out of the product. `GpuRegisters` (GP1 file and GPUSTAT), `ScanlineClock`
   (line, vblank and field timing) and `GpuReadPort` (GP0 C0 words from `ResolvedVram`, GP1(10)) answer the guest;
   GPUSTAT's idle and ready bits follow the tap's framing. Re-expressed from psx-spx on 2026-12-06 (issue 0220). The GPU section carries our registers, clock and read latch and the tap's E1-E6 words
   (layout 14); a save inside a GP0 command or a VRAM read is refused. Test program checked scenes 0 pixels differ;
   bench pictures identical (two runs each), guest instructions equal, game logic 32.8 to 30.9 Minsn per frame.
   Tomba! 2 town boot and Spyro 3 boot presents identical to main (two runs each), cadence lines unchanged; a Tomba!
   2 town state saved and loaded shows whole. Per logic frame: Tomba! 2 town "other" 14.3 to 12.1, Spyro 3 boot
   present 101.7 to 100.7. gpu.c stays only in the console oracle build; its deferral log is still in the fork.
   Landing check of the psx-spx version, 2026-12-06 on the Ally (Fedora 45 build): the Tomba! 2 auto-skip boot to
   the town (presents 600, 601, 800, 801) and the Spyro 3 boot identical to main over two runs each; a town state saved
   and loaded shows whole; test program checked scenes 0 pixels differ (`state` still aborts after a load, as on
   main). Per logic frame: Tomba! 2 boot "other" 12.6 to 10.6 Minsn, frame 148.9 to 146.8; Spyro 3 boot present 84.9
   to 83.9. States saved before GPU layout 14 no longer load.
2. **Depth groups without rows.** A group needs no member to need another's depth, which an exact integer test of
   the placed triangles' interiors decides (candidates from a coarse grid over their bounds); the same test serves
   `synced_`, and `written_` takes bounds. The native walk, its second `sortTriangle` and the sliver case go.
3. **Our own GTE** on `Core`'s registers, checked op by op against Beetle's.
4. **The record rasterizer on its own thread**, once the work it carries is the plan and encode alone.
   Done 2026-12-06: a record present's plan, encode and submit run on the render thread (`render/present_worker.*`).
   `RenderState::buildDisplay` takes what the build reads from the guest thread (record pointers, view, outline
   atlas, flags) and snapshots of the depth marks and shadow scenes, plus the device VRAM only when the build seeds
   the image (`RecordRasterizer::reaches`). `ShadowScenes::place` copies a scene a build still holds. Every other
   RenderState entry, a machine state save or load and a texture import wait for the build first (`settle()`).
   The device picture, timed submits and RenderDoc captures build on the guest thread. Shows stay on the window
   thread at their own deadlines, so no frame of latency is added: present 1 builds while the next logic frame runs,
   and the show at the next commit waits for it. `PSXPORT_DEBUG=perf` prints `cpu render-thread` and `cpu all-threads`.
   Ally, unpaced, ires 0, fps60, 3840x2160, two runs a build against main 7ff06b8c, mean Minsn per logic frame on the
   guest thread (frame) and the render thread:
   - Tomba! 2 town: frame 112.9 to 70.7, render thread 42.2, all threads 112.9 (+0.01);
   - Tomba! 2 open water: frame 54.3 to 33.6, render thread 20.7, all threads 54.3 (+0.01);
   - Spyro 3 boot: frame 116.1 to 87.0, render thread 29.0, all threads 116.1 (within spread).

   Presents (Tomba 150-153, Spyro 3 1200-1203) are byte-identical in all four runs of each scene. The cadence and
   record lines are unchanged.

Done, item 3 (2026-12-05): `psx::cpu::GteEngine` (`runtime/psx/cpu/gte/`) runs every command, FLAG bit, saturation,
the UNR divider and the register ports on `Core`'s register file with no binding; Beetle's gte.c left the product and
stays only in `tools/oracle/gte_compare`, which ran both GTEs op by op with 0 mismatches over 40,983 commands the
Tomba! 2 town boot and Spyro 3 boot logged (`gteops` channel), 20M randomized commands and 10M randomized port
steps (the test program issues none). Pictures identical to main (two runs each; a Tomba! 2 state saved and loaded
too). Per logic frame: Tomba! 2 town boot game-logic 52.95 to 50.33 Minsn, replay 48.23 to 46.14; Spyro 3 boot
present 101.71 to 100.66, replay 44.04 to 43.52; run-to-run spread 0 on both builds.
Later the same day the engine was re-expressed from psx-spx and named through `gte_registers.h`: the divider and
seed table in psx-spx's form, one 44-bit MAC check at the psx-spx bound, DPCS/DPCT/INTPL/DCPL on one far-colour
step. Pictures and counts unchanged; `gte_compare` reports Beetle's off-by-one 44-bit flag as a separate boundary
count (`docs/prior-art.md`, `docs/oracle.md`).
Landing check, 2026-12-06 on the Ally: presents identical to main over two runs each on Tomba! 2 states main saved
(the town after auto-skip, Coal-Mining Town, Donglin Forest; the older town and bug-report states no longer load at GPU
layout 13) and the Spyro 3 boot; a town state saved and loaded shows whole; test program checked scenes 0 pixels
differ; `gte_compare` 0 mismatches over 2M random commands and 1M port steps. Town per logic frame: game-logic 54.0 to
50.9, replay 49.8 to 46.7, frame 186.6 to 180.4 Minsn; Spyro 3 boot replay 44.6 to 43.5.

Done: the owner ledger books only under the `owners` channel and the ownership verdict is gone (psxport e046f360).

Done, step 2 (psxport 70fa5a54, b8a9bb37): depth groups and blending reads test placed triangles
(`PlacedTriangles`, a 32-native-pixel grid of candidates); `written_` takes bounds; the native walk, the sliver case
and the row areas are gone. A depth run is its group's number, so two groups no longer draw as one run where one
has no shape in a plane between the other's (the parity bit did, about 7 times a record on the Spyro 3 boot).
Tomba! 2 town: picture byte-identical, present 96.5 to 68.2 Minsn per logic frame, target syncs 36 to 40 per
present. Spyro 3 boot: present 125.8 to 114.3, draws 435 to 243 per present; about 20 pixels a frame change
where two triangles that share a scaled sample but no native pixel used to sit in one group, and now depth decides.

Step 1, first piece (psxport and psx-tomba, 2026-12-04): a replay's packet pools are put back as one copy
(`ReplaySection::packetRanges`, `WriteRollback::restoreWhole`) instead of journaled store by store. Tomba! 2 town:
pictures identical to the build before (frames 300-303, in-betweens included, two runs), replay 53.5 to 50.9 Minsn
per logic frame. Running the replay over a `HostMemory` copy instead (every guest access to the pool routed to host
bytes) was built and measured first: its per-access range lookups cost more than the journal they replaced (replay
53.5 to 58.2, and a check on every guest access outside replays), so it was dropped.

Step 1, store and load path (psxport fan/emit-path, psx-tomba fan/emit-path, 2026-12-05). A frame-pointer profile of
the town (instructions, presents 700-1300) put a quarter of game-logic and a third of replay in the guest memory
path: `host_ptr`/`mem_r*` calls, `bookStore`, an executable-write notice per store that the interpreter had nothing
to drop for, and in replays `WriteRollback::note` (packet stores scanning the whole ranges, and a 52-byte vertex
place logged per packet vertex). Now loads and stores are inline in `Core`, notices reach the executor only while it
translates, a replay logs a place only where one was placed when the run began, and Tomba's pass forgets its pool's
spent places when it rotates the pool. Median Minsn per logic frame over the last 300 frames of the town boot:
game-logic 52.61 to 47.37, replay 47.94 to 42.13, frame 179.72 to 168.12 (two runs each, spread under 0.03).
Spyro 3 boot (mean over 824 frames): present 99.46 to 95.72, replay 42.03 to 39.41. Test program bench-field:
game-logic 32.73 to 30.60. Pictures identical to main on all three, two runs each; `vramcheck` 0 differing.
Left: the packet words still pass `bookStore` and the OT walk still reads guest RAM. 5% of game-logic is SPU
catch-up that FUN_800998E4's voice-envelope reads trigger, not waste.
Landing check, 2026-12-06 on the Ally, over the GTE engine: presents identical over two runs each on the town,
Coal-Mining Town and Donglin Forest states and the Spyro 3 boot. Town per logic frame: game-logic 50.9 to 44.6, replay
46.7 to 39.3, frame 180.4 to 165.7 Minsn; Spyro 3 boot present 101.7 to 96.5, replay 43.5 to 39.8.

Each step lands when the picture is unchanged (plans or presents compared across two runs of each build) on Tomba!
2 and Spyro, and the frame's instruction count falls by the layer's share.
Done 2026-12-24, the sky op's clouds (psx-tomba issue 0105). Every pixel of a Sky op tested all 48 puffs; the plan now
marks the screen columns and rows each puff can show in (`SkyPuffReach`) and a pixel visits only those. On the Ally with
the player's settings the GPU was the limit: Tomba! 2 pump 30 to about 49 logic frames a second, busy 29 to 43, water 35 to 57,
CPU cost unchanged. Presents and guest RAM byte-identical to main in every run.

## Check it

`PSXPORT_DEBUG=perf` on the Tomba! 2 town (`psx-tomba/scratch/i0092/stops/s2.state`) and the Spyro 3 boot: the
`[perf] cpu` lines per phase, and one paced real-time walk at the end.

Done 2026-12-05, planner cost: each shape is placed once per commit for every set it meets; a set links members into
a fixed 64x32 grid only when asked; the written and read maps keep rects until a read lands in their bounds; a
polygon's op, depth mark and clips are computed once for both triangles. Per logic frame, present: Tomba! 2 town
64.5 to 53.5 Minsn, Spyro 3 boot 101.7 to 91.2, bench-field 16.1 to 12.3; draws and syncs unchanged (631/28,
243/1, 685/682), pictures identical to main in two runs each. bench-field's 682 syncs stay: each quad overlaps its
neighbour's blend and RADV reads the destination unordered. About 5k instructions a primitive remain, in
`addTriangle`'s clip and setup math.
Landing check, 2026-12-06 on the Ally (Fedora 45 build): presents identical to main over two runs each on the town,
Coal-Mining Town and Donglin Forest states and the Spyro 3 boot. Present per logic frame: town 66.6 to 55.1, Spyro 3
boot 97.5 to 87.0, the other two states 7.1 to 5.7 and 12.6 to 10.1 Minsn; game-logic and replay unchanged.
Done 2026-12-09, game-logic on x86-64: guest code ran on the interpreter there (the recompiler had only an ARM64
backend), about 200 host instructions a guest one. The recompiler gains an x86-64 backend, and a store reaches the
invalidation owner only when it touches a word some translated block was read from (one bit test in
`Core::writeGuestMemory`: 10.6 M notifications a run fall to 0.27 M). Tomba! 2 pump state, 400
logic frames, fps60, mean Minsn per logic frame, two runs each (spread 0.0%): game-logic 18.50 to 16.24, replay 12.95
to 12.71, audio 0.82 to 0.42, frame 40.12 to 37.20, all threads 57.80 to 54.87. RAM, scratchpad and presents identical
to the interpreter build after 400 frames. Spyro 3 boot into its demo, 2400 logic frames, run totals: game-logic 15.48 to
5.55 Ginsn, replay 66.1 to 44.9, frame 164.3 to 109.3; presents 1100 and 2000 (the demo) identical between the
recompiler and `PSXPORT_EXEC_INTERPRET`, two runs each.
Done 2026-12-09, the render thread's per-triangle cost, measured. Tomba! 2 pump state (Fedora, unpaced, ires 0 at
8x, fps60, 3840x2160, the player's settings at aspect 3): 51.05 Minsn per logic frame, two plans a logic frame of
about 2,700 polygons, 3,770 triangles and 4,100 shapes (2,400 on the image, 1,700 on a margin canvas), about 4,880
host instructions per drawn triangle; the same at ires 1, so nothing on the thread scales with the scale. By
instruction samples the planner is about 70% of the thread and spread over about ten steps, none dominant: the
console's interpolant setup and corner fill about a third of it, the placed-triangle sets (depth groups, blend
syncs) a fifth, shape and rect copies a tenth, the written and read maps the rest. SDL_GPU and RADV take about a
quarter of the thread: 943 draws and 775 pipeline binds a present, and the SDL fork's Vulkan backend rewrites the
descriptor sets after every pipeline bind, about 9% of the thread on its own.
Two causes removed at their owners: a triangle's reach is decided before its interpolants are set up, and a
primitive builds its margin op only when it drew a margin (`addTriangle`, `addCanvasMargins`); and `WrittenMap`
answers an ask that meets none of its marked 16-pixel tiles without flushing its rects into the row bitmap and
walking the ask's rows (one plan in two flushed on 2,297 of 3,001 texture-read asks, all answered "no"), its tiles
marked only when the map is asked. Two runs a build against main, run totals per logic frame, spread 0.0%:
Tomba! 2 render thread 51.05 to 48.99 Minsn (4,877 to 4,681 instructions a triangle); Spyro 3 boot 30.61 to 30.26
(2,842 to 2,809). Presents byte-identical to main in all runs (Tomba! 2 300 and 301, Spyro 3 1200-1203), draws,
syncs and triangles unchanged. Tried and dropped: colours set once for a flat triangle and no depth for an untested
one (no gain). Left: one `Placed` store shared by both sets and placed from integers on the unclipped path, and
shapes built in place in `plan_.shapes`.
Done 2026-12-09, the descriptor-set rewrite. The SDL fork's Vulkan backend (`SomeoneIsWorking/SDL` 53138c26 on
`psxport/release-3.4.20`, pinned in `vendor/target-platform`) marked all four graphics descriptor sets dirty on every
pipeline bind, so each switch fetched, wrote and re-bound them. It now keeps each bound set while the next pipeline's
layout for that set is the same deduplicated `VkDescriptorSetLayout` (no push constants, so equal set layouts are
compatible), and writes or binds only when a binding call, a new uniform buffer, a changed in-pass read view or a
render pass end invalidates it. Metal and D3D12 are untouched; upstream SDL main has the same unconditional dirtying
and no issue or PR on it (checked 2026-12-09). Two runs a build against main, run totals per logic frame, spread
under 0.01%: Tomba! 2 pump state render thread 48.98 to 44.30 Minsn (all threads 119.58 to 114.90); Spyro 3 boot
30.25 to 28.64. Draws and pipeline binds unchanged; presents byte-identical to main in every run (Tomba! 2 300 and
301, Spyro 3 1200-1203), Tomba! 2 RAM too. The Khronos validation layer reports no descriptor error; it reported
`VUID-vkResetFences-pFences-01123` on main and patched alike.
Done 2026-12-09, the two restructures named above. A plan places each shape's triangles once into one `PlacedStore`
(`gpu/record_raster_regions.h`), which both `PlacedTriangles` sets index; an uncut triangle and a rect place from
whole pixels with no rounding. Shapes are built in place at the end of their plane's `plan.shapes`; the op being
planned keeps only their indices (`addOpShape`), and a batch ends at the committed count. Two runs a build against
main fc73ceae (before the SDL pin), run totals per logic frame. Render thread on the Tomba! 2 pump state: 49.05 to 48.98 Minsn (4,687 to 4,680 a
triangle). Spyro 3 boot: 30.32 to 30.16 (2,815 to 2,800). Spread 0.002%. Presents byte-identical to main in all four
runs (Tomba! 2 300/301, Spyro 3 1200-1203), and draws, binds, syncs and triangles are unchanged. Tomba! 2 at ires 1:
47.86. Rebased on the SDL pin (a3e37c37): pump state render thread 44.29 Minsn, presents 300/301 identical
in two runs.
These two steps were estimated at 15 of the planner's 70 points and gave a tenth of a point. A plan makes about 1,700
grid queries and 14,000 candidate interior tests, and the tests cost, not the placing or copying. Precomputed edge
steps per placed triangle saved 0.005 Minsn a frame and were dropped. Left, by instruction samples: `addTriangle`'s
setup (interpolant planes, perspective weights and corner colours in doubles) at about a quarter of the thread and
the set queries at about a sixth.
Done 2026-12-09, that fence reset traced and fixed. `SDL_SubmitGPUCommandBufferAndAcquireFence` clears the command
buffer's auto-release, so psxport's `RenderDevice::release(lastPresentFence_)` (`RenderState::showPresentImage`) drops
the only reference while the submission is still pending; SDL (the fork and upstream main alike) put that fence back in
its pool and the next submit reset it (121 pending resets in 60 frames). The fork (`SomeoneIsWorking/SDL` 4fbabc58)
now resets and reuses a pooled fence only once `vkGetFenceStatus` says it signaled, creating a new one otherwise; the
release stays legal on the psxport side. Validation layer on Tomba! 2 (400 frames) and Spyro 3 (1300): zero messages,
from 10 `01123` before. Presents byte-identical to the previous pin in two runs each (Tomba! 2 300 and 301, Spyro 3
1200-1203); render thread total +0.06% Tomba! 2, +0.04% Spyro 3 (status query per pooled fence), p50 and p99 per frame
unchanged. Evidence in psx-tomba `scratch/fence/summary.txt`.
Done 2026-12-09, `addTriangle`'s setup rewritten at its owner (`gpu/record_raster_setup.cpp`), every result bit for
bit what the doubles gave. Each channel's slopes come from shared edges in one templated `setupChannel`, and a level
channel takes its plane directly. A flat triangle's corner colours are rounded once. An uncut perspective triangle
takes each corner's texel from its own vertex, where the weights are exactly 1 and ±0. The uncut test is done in
integers before any clipping. `std::floor`/`std::ceil` calls became inline `floorWhole`/`ceilWhole`. A triangle
returns its op's flags, not a whole op to copy and compare. Rounding a colour skips the negative case. In the set
queries, a candidate's bounds are tested inline and its interior test separates on the cross before comparing
corners. Two runs a build against main 1f5af2f1, run totals per logic frame, spread 0.05%. Render thread on a Tomba! 2
pump state 44.28 to 42.16 Minsn (−4.8%; the state is new, made from the pig report's `repro.pad` at present 1490, as
the old one was gone). Spyro 3 boot 28.57 to 26.60 (−6.9%). Presents byte-identical to main in every run (Tomba! 2 300
and 301, Spyro 3 1200-1203, the same hashes as planner2's main). Tried and dropped: one reach test per clip (+0.02%),
hoisted plane origins (no change). Left, by instruction samples: `addTriangle` at about 11 Minsn a frame (from about 13),
still a quarter of the thread. That is the per-corner colour, texel and depth planes in doubles, Sutherland-Hodgman
on cut triangles, and five channels of 64-bit divisions. The set queries are about a ninth.
Measured 2026-12-09, the whole frame by phase (psx-tomba issue 0105, `scratch/cost3/`): on the pump state the render
thread is 42.2 Minsn a logic frame, game-logic 28.6, replay 25.2, the OT walk 9.6 and the present 6.7. Guest code is
under 1% of the guest thread; the draw section's native emitters, run once for real and once per in-between, are most
of game-logic and replay. psx-tomba's open sea stopped building tiles the view does not show (game-logic and replay
each down 1.2), presents identical. Left by size: the draw section's ground and field-object emitters (about 2,250 host
instructions a ground record), then this thread's `addTriangle`.
Done 2026-12-09, projections reused at the GTE (`gte/gte_projection_memo.h`, psx-tomba issue 0105). A corner's RTPS
or RTPT results are a function of its vertex, CR0-CR7, OFX, OFY, H, the command's sf and lm and the place mode, so
under a `ProjectionMemoScope` the engine keeps each corner by vertex and a repeat takes MAC, IR, SZ, SXY, FLAG bits
and place from it; an RTPT whose three corners are all kept writes the FIFOs once. The memo compares those registers
on every command, so a camera change never answers from another camera. `EmitMemory` reads over the guest now
inline (host-memory reads stay out of line). Tomba! 2's ground and field-object leaves open the scope: two runs a
build, game-logic 27.42 to 24.41 and replay 23.99 to 20.68 Minsn a logic frame on the pump state, presents 300/301
byte-identical to main in every run. Opt-in, so no other title's GTE path changes.
Done 2026-12-09, the guest store path. Every packet `EmitMemory::storeWords` wrote went through `Core::mem_write`, which
called the executable-write owner without the code-word test single stores already took, so each packet reached the
recompiler's `invalidateRam` (about 1,550 notices a logic frame on Tomba! 2's busy village, none dropping anything).
`GuestExecutor::storeReachesCode` now takes a span (a masked test per 64 words of the recompiler's code-word bitmap,
the same bits `invalidateRam` tests first) and `mem_write` asks it before notifying; `Core::bookStore` is inlined into
each store, and `VertexPlaces::note` calls its allocator only before the first place. Invalidation stays exact: a
frame-exact warp from the busy state to Coal-Mining Town (`pause`, `warp 3/0`, `step 900`) drops 27 translated
blocks on both builds with RAM at frame 903 identical, while the module-load notices that reach the executor fall
from 297 to 26. Fedora, unpaced, ires 0, fps60, 3840x2160, two runs a build against main (psxport 9166948f), mean
Minsn per logic frame, spread under 0.01% on Tomba! 2:
- Tomba! 2 pump: game-logic 24.41 to 23.28, replay 20.68 to 19.94, all threads 104.02 to 102.06;
- Tomba! 2 open water: game-logic 10.26 to 9.99, replay 7.72 to 7.41, all threads 42.76 to 42.15;
- Tomba! 2 busy: game-logic 24.36 to 23.22, replay 21.10 to 20.35, all threads 103.13 to 101.12;
- Spyro 3 boot (824 metered frames): present 35.83 to 34.81, replay 26.78 to 25.45, frame 62.98 to 60.62.

Presents (Tomba 300/301, Spyro 3 1200-1203) and guest RAM at the run's last frame are byte-identical to main in every
run; the render thread is unchanged. Crash 1 boots 3000 frames hidden clean on the change (psx-tomba
`scratch/stores/`).
Done 2026-12-09, the ordering-table walk (psx-tomba issue 0105). Temporary per-stage meters in `submitOrderingTable`
split Tomba! 2's walk (the "other" phase, 9.5 Minsn a logic frame on the pump state): the tap's per-command decode and
record about 4.2, host packets about 2.7, place lookups about 1.3, slot and node bookkeeping about 0.6; the
`PlaceWeld` at the seal is another 0.85 a record in the present phase. Host packets went word by word through
`Gp0RecordTap::onGp0`, each word building a 64-byte place; a quad decoded its command twice to find its placed words,
and every lookup copied the noted place out of `VertexPlaces`. Now a host packet takes the tap's packet framing with
its own places (`Gp0Packet::hostPlaces`); a command's places are looked up once, by pointer (`VertexPlaces::find`);
`VramMirror::drew` marks the drawn and pending bitmaps in one pass; `FrameRecord::append` builds the entry in place;
and a weld tells its slots from an earlier weld's by number instead of clearing them after itself. Fedora, unpaced,
ires 0, fps60, 3840x2160, two runs a build against main (psxport 8ed474d8), mean Minsn per logic frame, spread under
0.3%:
- Tomba! 2 pump: other 9.51 to 8.48, present 6.72 to 6.59, all threads 102.06 to 100.90;
- Tomba! 2 open water: other 4.74 to 3.98, present 2.73 to 2.68, all threads 42.13 to 41.32;
- Tomba! 2 busy: other 9.61 to 8.54, present 6.77 to 6.63, all threads 101.15 to 99.95;
- Spyro 3 boot (824 metered frames): present 34.81 to 34.27, frame 60.62 to 60.05.

Presents (Tomba 300/301, Spyro 3 1200-1203) and guest RAM at the run's last frame are byte-identical to main in every
run. At ires 1 the pump's other phase is the same 8.48. Left in the walk by instruction samples: `recordPolygon` and
`onPacket` (about 0.85 each), the weld (about 1.15 over the seal and the in-betweens), `drawBounds` and the bitmap
marks (about 0.7) (psx-tomba `scratch/otwalk/`).
Done 2026-12-09, the vertex place table (psx-tomba issue 0105). Each word `VertexPlaces` placed kept 68 bytes: its
word, the place (40), the placing site and a 20-byte translation depth unit. Only a guest CTC2 of TRZ reads that unit,
through a GPR an LW of a tagged translation word loaded (Spyro's moby list, `guest_moby_visibility`); the stores, the
OT walk, the replay and the record read only the place and site. The table now keeps 48 bytes a word
(`PlacedWord`), and a translation lives beside it in its own array under a bitmap, allocated by the first translation
note, so Tomba! 2 never allocates it (table 35.7 to 25.2 MB). Fedora, unpaced, ires 0, fps60, 3840x2160, two runs
against main (psxport 51a2c7b1): flat in instructions (Tomba! 2 pump game-logic 23.276 to 23.288 Minsn a logic frame;
Spyro 3 boot present 34.34 to 34.43, replay 25.42 to 25.36, frame 60.11 to 60.15); the gain is bytes, `note`'s
samples falling by about a third. Presents and guest RAM byte-identical to main in every run.
Done 2026-12-09, `addTriangle`'s corners. A colour channel has no fraction, so its plane's doubles are exact: at a
whole target pixel its value is a whole number of 2^-25 steps, and kColourStep is a power of two. Each colour channel
now keeps that value at (0, 0) as an integer (`ChannelSetup::fixed`); an uncut or flat triangle takes its corner
colours from it by integer adds and a shift, and a cut one builds the same plane doubles from it. Texel limits of
corners with no fraction are taken whole, and `clipPolygon` drops its all-inside test, which its one caller has
already failed. The 64-bit slope divisions stay: one instruction each, and no shared reciprocal reproduces their
truncation. Two runs against main, Minsn a logic frame, spread under 0.1%: render thread Tomba! 2 pump 42.15 to
41.85, open water 16.75 to 16.63, busy 40.72 to 40.44, Spyro 3 boot 26.69 to 26.28; at ires 1 the pump's render thread
falls by the same 0.32. Presents (Tomba 300/301, Spyro 3 1200-1203) and guest RAM byte-identical to main in every run
(psx-tomba `scratch/places/`). Left in `addTriangle` by samples: the slope divisions, the cut path's doubles and the
per-corner depth (`inverseDepth`, two divisions by the scale a corner).
Done 2026-12-26, Toy Story 2 levels 12-14 (psx-toy-story-2 0099): blends wait for a shared sync and opaque palettes do not
blend, target syncs per present 111 to 26 on level 14; palettes the game fogs by drawing them are kept in the mirror, 26
GPU read-backs a frame to none and 337 to 100 Minsn a logic frame on level 13.
Done 2026-12-26, stores and block entry (psx-crash-team-racing 0055): a guest store (`Core::storeFromGuest`), the block lookup,
the writer latch and the remembered dispatch verdict compile into their callers. Crash Team Racing 4 to 5% fewer
instructions a logic frame in two runs each.
