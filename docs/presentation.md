# Presentation: the one renderer

Every title presents through one renderer: the GPU device executes the guest's GP0 stream, each logic
frame's executed work is a `FrameRecord`, and the record rasterizer draws it on SDL3 GPU. There is no
second draw path. This doc owns what the renderer is, its frame fence and pacing, interpolation,
widescreen and how each part is tested.

## Order of work

1. **Match Beetle.** The guest runs as it does on Beetle: same devices, same GP0 stream, same frames.
   A real frame is proven by oracle compare (`oracle.md`, `tools/oracle/compare.py` and
   `picture.py`), never by eye or by a counter.
2. **Replay the title's draw section** for each in-between (Interpolation): the guest's own draw code
   at blended inputs, inside a redraw that puts every store back. A native override stays only where a
   feature needs what no guest word holds (a depth, a widened cull, a place between pixels).

## Structure

```
guest CPU ─ GP1, DMA2/OT walk               gpu_ports, ordering_table, gp0_command
   │
GpuDevice                                     GP0 framing, GP1/GPUSTAT/GPUREAD, display mode, VRAM
   │  each executed command is appended, in execution order, to
FrameRecord N                                 primitives and VRAM ops; a primitive may carry a key
   │
FramePresenter                                seals N, keeps the last 3 drawing records, owns cadence
   │  every in-between: S with the title's draw section replayed at t (ReplayFrame)
RecordRasterizer (VK)                         replays N into the VRAM image; draws the replayed frame
   │
DisplayPresenter → RenderState          one present per frame or in-between; captures, counters
   │
present plan / sink                           viewport, letterbox, window
```

| module | owns |
|---|---|
| `gpu/gpu_device.*` | the GPU per `Core`: GP0 into the record tap, GP1, GPUSTAT, GPUREAD, VRAM as readers see it |
| `gpu/gpu_registers.*`, `display_registers.*`, `scanline_clock.*` | the GP1 register file and GPUSTAT word (psx-spx); the display area (incl. PAL); the scanline, vblank and interlaced-field clock |
| `gpu/gpu_read_port.*` | GPUREAD: a GP0(C0) read's words from `ResolvedVram`, GP1(10) answers |
| `gpu/gpu_ports.*` | GP1 writes at the device's scanline clock, DMA2 block and linked-list modes; titles call `core.gpuDevice()` for GP0, GPUREAD, `loadImage` and `vram` |
| `present/render_mode.h` | the Core's `RenderPath` (`record` or `device`) and its parse |
| `present/frame_record.*` | ordered primitives and VRAM ops of one logic frame |
| `gpu/gp0_record_tap.*` | executed GP0 command to `FrameRecord` entry, with its packet's writer |
| `present/guest_redraw.*`, `core/write_rollback.h` | `GuestRedraw`: a guest draw routine run again for an in-between, every store put back, registers and GTE restored, devices and guest time held (`SideEffectMode::Discard`) |
| `gpu/ordering_table.*` | OT node decode and `OrderingTableWalk`, the one walk of a table as the GPU draws it (guest nodes, host packets, moves through `drawnPacket`, which the redraw capture shares) that the DrawOTag submit and the debug views (`scene`, `otattr`, `otwhere`) share; `OtTables`, the title-named tables whose bucket heads tag each entry's slot |
| `gpu/host_packets.*` | `HostPackets` (`Core::hostPackets`): GP0 packets a title draws inside one DrawOTag walk without guest RAM, each just before a named node of the walk from a named root, and guest packets the walk draws moved; fixed storage, and running out is a named fault; a packet before a node the walk never enters is left out, with one error line a run |
| `gpu/draw_list_cycle.*` | a draw list that revisits a node. The DrawOTag walk stops at the revisit. The console's DMA loops there while the CPU runs on and leaves when the guest rewrites a link of the loop, so a first cycle in a table is one `[gpu:warn]` line and the frame keeps what was drawn before it (Tekken 3 issue 0033). A table whose previous walk ended at a revisit too is the console hang: `DrawListCycles` refuses it and latches the presentation device off (`FaultCause::DrawListCycle`, one error line naming the node, the refusing walk and the writer of the edge into it), so nothing of that frame reaches the GPU and the session ends with the player told. Title chain walks (`PacketChainWalker`, title bin walks) refuse their first revisit; `LinkCycleCheck`, the cycle check of every linked draw-list walk (OT walk, `PacketChainWalker`, title bin walks). A record past `FrameRecord::kMaxEntries` or its pools is a named fault: the image cannot skip a record |
| `present/packet_chains.*` | the packets of a chain a replayed section linked, captured with their words' places |
| `frame/frame_presenter.*` | N and the last three records that drew, which record each present shows, cadence, both presents through the backend |
| `present/display_presenter.*` | `DisplayPresenter` on `Game`: each present and in-between through its `RenderState`, the present counters, `PSXPORT_SHOT_AT`/`PRESENT_SHOT_AT`/`GPU_DUMP` captures |
| `gpu/record_geometry.*` | the VRAM rect an entry writes; a flat rectangle's extent |
| `gpu/record_raster_setup.*` | a record's coverage and interpolants by the console's rules, at scale, per plane, in read-safe batches |
| `gpu/record_raster_regions.h` | written-pixel map and VRAM-wrapped rects the batch split reads |
| `render/record_rasterizer.*` | rasterizes a record in order into the VRAM image and display canvases; `presented()` |
| `render/record_present.cpp` | `RenderPath::Record`: current record to the present source, `shot` |
| `render/render_state.h`, `render_present.cpp`, `render_screen.cpp` | `RenderState`, one Game's present: the display picture (record image or device VRAM) through the present plan straight into the window at show, or a host picture or a pane's picture into the present image, then to the sink or a pane |
| `render/render_readback.cpp` | what was presented, read back: `shot`, present shot, VRAM regions |
| `render/render_device.*`, `render_submit.cpp`, `render_window.*` | `RenderDevice`: the SDL3 GPU device, its samplers and pipelines, uploads, downloads, submits and fault latch, the one window and swapchain, the RmlUi library |
| `present/guest_widescreen_projection.*` | the one widescreen API: title aspect and guest projection widening |

Draw order is OT slot order (below). There are no bands, layers or painter ranges.

## Render paths

`PSXPORT_RENDER_PATH` (`config.md`) picks one of two per Core; `Game`'s constructor installs it and logs
`render path: <name>`. The REPL and debug server `renderpath` command switch it live.

- **`record`** (default): presents `FramePresenter::currentRecord()` through `RecordRasterizer`. Every
  title ships on it; widescreen and interpolation exist only here.
- **`device`**: presents the device's own VRAM display rect, 4:3, with no in-betweens. It is the reference
  picture for comparing a record present against.

Host readers of VRAM (`GpuDevice::vram()`, a `DeviceVram`) read `ResolvedVram` (`gpu/resolved_vram.*`): the
mirror's words, and for pixels a draw may have written, the record image at native scale, resolved once through
`gpu::DrawnPixels` (`RenderState::resolve`, `RecordRasterizer::readNative`) and kept in the mirror until a draw
writes them again. The image is first brought to the last sealed record (`RenderState::catchUp`); pixels the
record in progress drew come from that record's prefix drawn over the image on the in-between plane, leaving the
chain alone. Each native pixel reads its S x S block's (0, 0) sample. The image carries the port's own additions
(replaced button glyphs, a host sky), so a read-back sees them. A drawn read with no image to answer it (render
device off, a load before its first show) is a named fault.

Beetle's `gpu.c` is not in the product (plan 0219 step 8); it is built only inside the console oracle
(`tools/oracle`). The device's registers are written from psx-spx's GPU chapter (issue 0220): `GpuRegisters` holds
GP1(00-09) and composes GPUSTAT from them, the scanline clock, the tap's draw environment and its FIFO state
(`Gp0RecordTap::fifo`: bit 26 between commands, bit 28 cleared from a polygon's or line's command word until it
runs); `ScanlineClock` counts 3413 video clocks a line at 53.693175 MHz (3406 in PAL mode), 263 lines a frame (314
PAL, 262/263 and 312/313 interlaced), its field turning as vblank begins, run to the CPU tick at each GP1 write and
GPUSTAT read; `GpuReadPort` answers GPUREAD: a GP0(C0) read takes its rect from `ResolvedVram` when it starts, an
odd count's last word padded with 0, and GPUREAD otherwise gives the last word sent or GP1(10) answer. A new record image is
seeded from the mirror as written (`GpuDevice::writtenVram`). Picker art (`present/art_scene.cpp`) draws its raw
sprites on the CPU. A machine state carries the registers, the clock and the GPUREAD latch (GPU layout 15) and the
tap's draw environment as its E1-E6 words; a save while a GP0 command is partly sent or a VRAM read is unfinished
is refused by name.

## Record path

- **Tap.** `GpuDevice::gp0` gives each word to `Gp0RecordTap`, which frames packets by each command's word count;
  a word behind an unfinished VRAM read is a named fault in the device. Draw state and sprite flip come from the
  tap's own `Gp0DrawState` (E1-E6 and a textured polygon's texpage decoded from the words; GP1(09) is pushed
  from the registers after each GP1 write and GPUSTAT read). The tap keeps the GPU's CLUT cache itself
  (`(clut & 0x7FFF) | mode << 16`, reloaded through `GpuDevice::vram()` on a tag change, so a drawn CLUT resolves
  from the image; emptied by GP0(01) and GP1(00/01), kept across seals and in save states).
  `VramMirror` (`gpu/vram_mirror.*`) holds VRAM as uploads, fills and VRAM copies write it, with the GPU's mask
  test (GP0(E6h)) and wrap, plus a bitmap of the pixels a draw may have written since (draw bounds clipped to the draw
  area); a CLUT reload from undrawn pixels is checked against it. A state load seeds it from the state's native
  VRAM and resumes the record in progress the save carried (`Gp0RecordTap::resume`, its writes replayed into the
  mirror), or starts an incomplete one when the saved record was not complete.
- **Chain decode.** `gpu::decodePackets` decodes captured chain packets (`PacketChainWalker::capture`) with the
  same `Gp0DrawState`, so a chain that never reached the device yields the entries the tap would have recorded,
  with the CLUT left unresolved (`clutWord` only). Seeded from a `RecordDrawState`, it starts with E1's flip,
  texture-disable and dfe bits clear.
- **Seal.** `FramePresenter::commit` seals one record per logic frame. It keeps N, which is replayed, and
  the last three records that drew a primitive; a record that drew nothing is no picture. A record
  sealed inside an upload carries the pixels received so far and the next record the rest; an upload cut short
  by GP1(00)/GP1(01) records the pixels the device wrote (`Gp0RecordTap::flushUpload`, whole rows and row parts).
- **Raster.** The image is VRAM at scale S (RG8 1555). A record applies only on top of the record
  before it (`sequence == applied + 1`). The device's VRAM seeds it only when it is first made, after a state load
  and for the record a state load interrupted; any other gap is a named fault. A record no present drew (a frame
  shown as the device picture, a dropped present) reaches the image at the next commit (`RenderState::catchUp`).
  A scale change carries the image over by a nearest-sample blit instead of a reseed. Sequence 0 is the presenter's empty record; the device's records start at 1. A polygon draws as real
  triangles through the hardware rasterizer (since 2026-11-17, `docs/plans/hardware-triangles.md`): coverage follows
  the GPU's fill rule, not the console's edge walk, and the CPU sets each corner's texel interpolants from
  the console's setup at S (start at the leftmost vertex, slopes truncated to 12 fraction bits) so the hardware's value
  at a pixel centre is the console's at that pixel. Colour comes from the same setup as integers (`record_colour.glsl`):
  each channel's value at the shape's first pixel and its steps, which `record.frag` sums at the pixel as the console's
  8.24 walk does, so a value on a whole step never lands one below it through float interpolation (psx-tekken-3 0029).
  A curved patch's sub-triangles interpolate their corners' colours instead. The rasterizer's rules (setup, line walk, texture window, CLUT
  reads, blend, mask) are written from psx-spx's GPU chapter and checked against the device by `bench.py check`;
  none is taken from Beetle's GPL `gpu.c` (issue 0220). A triangle is clipped to
  the draw area on the CPU, and its texels are held to its vertices' UV range (low to one short of high, as
  DuckStation does), since the hardware covers edge pixels the walk does not. Sprites, lines and transfers draw as rects. `record.frag` evaluates texel, modulation, blend and mask
  per pixel. It does not dither: the host picture keeps full colour precision while the device dithers as the guest asks, so a dithered draw reads back with full-precision colours. The console shows 5 bits per channel (low three bits zero), so the host picture reads on average 3-4 levels per channel brighter than the console's (psx-spyro 0213: 71/143/56 against 68/139/53; dropping the product's low three bits removes 2.4-3.9). Each op reads a
  snapshot of the image; an op whose texels overlap the native pixels an earlier op in its batch may write starts a
  new batch, a triangle's writes being the native pixels its placed bounds reach (`addTriangle`). A polygon's two
  triangles commit as one op unless their ops differ, the second reads what the first writes, or the two meet where
  the op blends unseen or joins a depth group (`addPolygon`, `secondFollowsFirst`). An op that reads
  its destination (a blend or mask test) starts one, or in-pass where reads are unordered takes a sync, only where
  its placed triangles' interiors meet one drawn since the plane was last seen (`unseen_`, the same `PlacedTriangles`
  test as depth groups), so a mesh's cells that share edges never split. Where reads are unordered, a blend that would need
  a sync waits (`deferred_`) while nothing after it covers, samples or writes what it draws, so many share one sync; a
  paletted op whose CLUT has no bit-15 entry cannot blend and reads nothing (`paletteBlends`). There is no CPU edge walk. A shape is built
  in place in its plane's `plan.shapes` and placed on the sub-pixel grid once, into the plan's one `PlacedStore`, which
  both sets index (an uncut triangle and a rect place from whole pixels, no rounding); a set links a member into its fixed grid
  only when a shape is asked about, and the written and read maps keep rects, marking their bits only when a read
  lands inside their bounds, so work nothing asks about is never done. A triangle
  whose stored places give it area where its words give none, such as a sliver a clip cut between two crossings
  that round to one word, draws and counts like any other. A batch's snapshot refresh covers every scaled pixel its
  shapes can reach. What a batch writes is kept as a few rects (`RecordPlaneBatch::dirty`), so a texture page written
  beside the drawn buffer never makes the before, in-between and snapshot copies span the VRAM between them. A line
  plans as one rect per pixel.
- **CPU-side VRAM.** `VramMirror` answers CLUT reads. A CLUT a draw may have written is read back from the image, which
  waits for the GPU and draws the frame so far again; a small opaque 15-bit sprite (a title fogging its CLUTs by drawing
  them darker) is drawn in the mirror too, so it is never read back. `PSXPORT_DEBUG=vram` names every read-back.
- **Scale.** S is the internal-resolution setting (`setires`, `mods.ires`). Vertices and the draw
  area scale; texels and CLUTs stay on the native grid; sprites, lines and fills cover
  S×S blocks; uploads replicate, copies run at full resolution. A texel reads the pixel of its S×S block
  where the fragment's UV falls inside it (a triangle's interpolant fraction, a sprite's pixel within its
  native pixel; `record.frag` `texel`): an uploaded block is uniform and reads as at 1x, while a block a
  draw or a placed copy wrote at scale shows its detail. 24bpp display keeps the device picture.
  `record.frag` finds a scaled pixel's native pixel by integer floor division; a float divide is inexact
  at S = 3 and puts each block's first row and column in the block before.
- **Texture cache.** `gpu.c` fetches texels through a cache that GP0(01), copy, upload, read, soft reset and
  `SetTPage` invalidate, so a draw sampling pixels drawn since the last invalidation may see stale lines. The
  record rasterizer has no cache: a textured draw reads VRAM as every earlier entry of its record left it (the
  planner starts a new batch where an op samples what its batch wrote).
- **Known differences from `gpu.c`.** A draw area below row 511 is clipped at 511 (the device wraps it). Texel
  rows are fetched `& 511`.
- **Interlace.** Drawing is progressive, as DuckStation's "disable interlacing": with 480-line interlace and E1 bit 10
  clear a console draws only the field it is not showing, but the record path draws every row, so a 480i screen
  is presented as a whole 480-line frame from the latest draw (Tekken 3's intro scenes and fights). The scanline
  clock still turns fields, so GPUSTAT bits 13 and 31 read as on a console.
- **Capture.** `RecordRasterizer::presented()` is the picture the last present showed (the VRAM
  image's display rect, a canvas, or an in-between copy). `shot`, `preseq` and the fps60 dump all go
  through `record_shot`, which downloads it and applies the present fade; nothing else reads it.
- **Check.** The test program's checked scenes read drawn pixels back through GPUREAD against what they drew
  (`docs/testprog.md`); `PSXPORT_DEBUG=recordcheck` logs the replay and resync counts.

## Frame model

Every present draws the record shown now (S, `t = 1`) or, at 60 fps, an in-between at `t` from the record
shown before (S', `t = 0`): S with the title's draw section replayed at `t` (Interpolation), or S as the guest
drew it. The VRAM image advances by the guest's own records only, so textures stay device-exact.

## Interpolation

**Replay.** A title whose `GameRuntime::replayFrame` returns a `ReplayFrame` draws its in-betweens with its own
draw code. Before each real run of the draw section the frame
driver calls `beforeDraw`: the `MotionSet` samples the title's tracks (guest words with a `Motion` each, or a
`MotionRule` for words that move as a unit, such as a keyframe pose). A track is one record or a run of them
(`MotionRecords`: a stride, an optional pointer to the first, an end byte, and a live byte or, for a pool whose
records carry no such byte, the title's `MotionLiveness`); two samples of a record pair at the same address only
while both are live, its `MotionKey` words hold and, where the title's allocator rather than the record's bytes
names a new object, its `MotionIncarnation` gives both the same life; an unpaired record is replayed as drawn. A PsyQ MATRIX moves by
`TransformRule` (rotation along the shorter arc, translation straight; a view matrix, `Translation::View`, moves its camera -RᵀT straight instead, so an object the camera follows holds its place on screen while the view turns: `gte_control.h:viewTranslationBetween`); a scroll by `RingRule` (each halfword the short way round its period, fixed or held in the record's next word; one that picks a flipbook's frame lands on a whole frame, its `step`); a 12-bit angle moves the short way round and
carries into the whole turns above it (`blend.h:turnedBetween`, rounded by `lerpTurned`; a title keeping a fraction below the
unit reads `turnedBetween`). Inputs that pair by the title's own rule (pools whose entries name lists of their own) are a
`MotionSource`, sampled and written with the tracks; its write returns what it drew and how much of that was
unpaired, reported at run end beside the tracks. The sample is S's moment: it sets S's draw entry
(`GpuDevice::noteSectionEntry`, over any GPU write before it), and the interval it ends is replayed for the fields since
the last sample, so the set covers the interval the presenter measures between the two records. The title calls `forget` at a cut it sees before the draw so the next sample pairs with nothing (a state restore forgets for it, `MachineState::restore`); a cut it declares after the draw holds the interval in the presenter. Once two samples pair the section is
re-run in a `GuestRedraw` for each k/n of the interval with the tracks written k/n of the way. While it runs,
`ReplayFrame::replaying` gives k/n, so a title override that reads or writes what no guest word can hold at a
fraction (a result each caller reads at its own index, an edge one row per draw) blends it there. A blended word is
whole; an override that draws from a tracked word reads its two samples (`MotionSet::pairedRecord`, through
`ReplayFrame::motion`) and the rule's unrounded value (`RingRule::exactHalf`) and places its vertices by the
difference (`EmitMemory::storeVertex`, or `GuestRedraw::writeVertex` from a motion source's write), so a one-unit step lands halfway rather than on one end. A motion source moves a copy packet the same way (`GuestRedraw::writeCopy`): its source, destination and size words each keep the part past their whole pixels, `decodeCopy` reads them into the copy's `CopyPlace`, and `addCopy` draws its rect at scale (`scaledCoordinate`, so two copies sharing an edge meet on one scaled row) and shifts its source read by the places' difference (`kOpShiftX/Y`); one that wraps VRAM or overlaps its source is drawn at its whole pixels. The chain head the
section returns is captured (`PacketChainWalker::capture`). At seal the captures belong to S; in-between k is S
with the one chain run the section names (`ReplaySection::linked`) replaced by the capture decoded under S's draw
state at that run (`FrameRecord::splice`, `gpu::decodePackets`). A chain the real frame sent on its own that the
section rebuilds from blended inputs without its device write (PutDrawEnv's DR_ENV and its clear fill) is named while
the section runs (`ReplayFrame::relink`); it is captured after the section's chain and replaces S's run walked from
the same head. CLUTs resolved by `RecordCluts`, by the row their entries came from: a chain that copies one palette
after another into the same CLUT row between its draws (Tomba! 2's fog bands) names a different one after each copy, so
S's copies and the capture's are followed in draw order. A row S sampled keeps its entries; one S never sampled is
read from VRAM. A palette cycle is the title's to declare
(`PaletteCycles::declare`, sampled with the set into `CycledRows`): each 16-entry row its owner uploads and the guest
table of frames it uploads from. A declared row S' and S both sampled (same attribute, 4-bit) as two different frames
of its table is blended k/n of the way from S''s frame to S's (each 5-bit channel by `lerpInt`, the STP bit S's, the
transparent 0x0000 never blended into, out of or landed on); any other CLUT change between ticks lands on S. A
replayed in-between keeps S's entries. Each captured word keeps the depth a draw site noted with it (`EmitMemory::capturedPlace`), so replayed primitives test
depth as the real present's do. A run that bakes an upload, a capture that does not decode, or no single matching
run (the section's, or one from a relinked head) gives no in-between, and an interval with no replayed set is held (`not-replayed`). An S whose draw never ran
the section (`ReplayFrame::replays`: a menu, a pause, a load) shows S as the guest drew it at every in-between. Spyro 2 and 3 replay their whole per-field draw body, state switch included; Tomba! 2 its field and room
draws. Check: Spyro 1 Stone Hill walking, `presentseq` advances
0.5 logic frames per simulated 60.00 Hz vblank, Spyro, Sparx and the gems move halfway between real presents, and
the `motion` debug channel counts each track's paired records.

- **Cut.** A title declares a cut from the guest's own state (camera cut, scene change, teleport);
  across a cut S is shown as drawn. No distance threshold.
- **OT slot.** Every record entry carries the slot it was walked in: the OT table and bucket index of
  the last bucket head the walk passed. A title names its tables (address and length from the guest's
  own OT variables, `core.otTables.name`, with its bucket stride and walk order); a table per display
  buffer shares one id. A title that flattens its buckets into one chain before the walk (Spyro) assigns
  each packet its bucket instead (`OtTables::assign`), good for one walk; a bucket it flattened empty
  is placed after the packet linked before it (`OtTables::placeEmpty`), so the walk still passes its
  head. The record keeps where the walk passed each bucket head.
- **Host packets.** A title that draws more than the guest's own packet storage holds (Mega Man X4's margin
  tiles past its 1,000-sprite arena) inserts them with `HostPackets::insertBefore(root, node, words)`: the walk
  from `root` draws them, in insertion order, right before it enters `node`, in the slot the previous node left
  open, as a guest link there would be. `insertAfter(root, node, packet, site)` draws a placed packet right after
  `node`'s own, in its slot (Spyro's added grass after its bin's last terrain packet): its words keep their
  vertex places and its draw site, so the record places and depth-tests it as that site's. A packet whose
  `PacketView::marginsOnly` is set draws only in the margin canvases' margins, never into VRAM or a crop canvas
  (`DrawPrimitive::marginsOnly`, the planner's `planeClips`): Crash's added world polygons that cross the 4:3 edge
  are cut there and leave the guest's picture as it drew it. Inserts, moves and
  replacements made inside a `GuestRedraw` are that redraw's own: lookups see only them, `PacketChainWalker::capture`
  draws the captured chain as the walk would (inserts around its nodes, each node's words through `drawnPacket`), and
  they go when the redraw ends (`HostPackets::open`/`close`), so a replayed section's host packets move with its
  in-between. A title that moves what the guest drew (X4's parallax layer shift and
  HUD anchor) names the packet with `moveX(root, node, dx)`: the walk draws its vertices `dx` columns over
  (`moveVerticesX`; a poly-line is refused) and the record keeps no GTE place for them. A title that changes more
  than x (X4's co-op player 2 gauge: its rows, tiles, CLUT and texture page) gives the node's words with
  `replace(root, node, words)`, as many as the node holds (otherwise the walk aborts); the walk draws them in place
  of the guest's, moved by the node's moves. Guest RAM holds only what the guest wrote. `discard(root)` drops a table the title is rebuilding unwalked; what a walk drew stays readable
  by the debug views until the next walk begins. Storage is 4,096 packets, 4,096 replacements, 16,384 words and 8,192 moves, reserved
  once; an insert, replacement or move past it, or into a walk, aborts naming the node, table and field, and so does a walk
  that ends without entering a node it was given (the title linked to a node off the chain). The machine state
  carries the store in the GPU section: the table built before a save is drawn by the first walk after a load.
- **Guest redraw.** A title whose objects are drawn by guest code it does not port can run that code
  again inside the logic frame for the in-between: `GuestRedraw` saves the CPU and GTE, arms
  `Core::writeRollback` so every guest store is noted and put back newest first (such a store binds
  no packet and notifies no code write), and runs the routine with devices unreached, interrupts and
  guest time held. The title writes the in-between's inputs through `writeWord` and the
  packets the routine linked are captured before the redraw ends (`PacketChainWalker::capture`); a run that does not return, or reaches a device, a syscall or a host service whose state lives
  outside guest memory (every BIOS call but the libc leaves, the pad work area), is refused: the rollback cannot put
  that state back, and a replayed `TestEvent` would take the card event the real frame waits for. A host body that
  reaches one stops there (`DiscardedRunTouchedDevice`), so a native loop polling a device status cannot spin.
  A redraw names the host services whose work is the real frame's (`GuestRedraw::applied`, a sound a draw starts):
  the Discard journal withholds each wherever the run reaches it (`SideEffectJournal::withhold`) and the call
  returns at its ra with the registers as it found them, so only call sites that read nothing back may name one.
  A redraw may keep some of its stores (`GuestRedraw::keep`, declared before the run): a store wholly inside a kept
  guest span, and the vertex places noted there, are not put back and are booked like any store, so a side pass can
  commit packets to the guest's pool and ordering table (Spyro 2/3's margin mobys) while its list and class writes
  go back; `keepNothing` puts them back too when the run is refused. A redraw opened inside another's run nests
  (`WriteRollback::arm` marks the log, each nested run has its own `run()`): its rollback puts back only what it
  wrote outside its kept spans, and the enclosing run still puts back everything, kept bytes included.
  A section names the guest ranges it rewrites wholesale (`ReplaySection::packetRanges`, Tomba! 2's two packet
  pools): each replay copies them once (`GuestRedraw::restoreWhole`) and puts the copy back at rollback, before the
  log, so a store wholly inside one is neither logged nor booked, and nothing kept there survives.
  Every redraw restores the scratchpad and the 16 KiB below the stack pointer the same way: they take most of a
  run's scattered stores.
- **Transform.** A track that moves a GTE transform by t blends it with `blendGteControl` (`gte_control.*`): the
  rotation turns along the shorter arc (`lucent::rotation::between`: polar decomposition, slerp) and its stretch moves element by element, so a
  spinning part keeps its size between frames; translation moves by t, rounded to the nearest integer with ties to
  even (`blend.h:lerpInt`), so an odd step at t = 0.5 favours neither frame. A singular matrix, or a mirror paired with a
  rotation, has no turn between them and blends element by element.
- **Line and poly-line packets.** A GP0 line packet decodes to one primitive per segment
  (`decodePolyLine`, first point to last through the terminator), each carrying its place, so a replayed
  strip places every line of it.
- **Sub-pixel place.** A screen vertex is a `gte::ProjectedVertex`: the SXY word the GPU reads and its place,
  where it lay before the word rounded it. The GTE hands SXY FIFO entries out only as that type
  (`Gte::projected`, the place from `GteEngine`'s projection push); `readData` of SXY0..SXYP aborts, and `writeData` to
  the FIFO places the entry on its word's pixel; `moveData` (a guest move of a placed word) gives it that word's
  place and site as noted, which `projected` hands back unscaled. `saveRaw`/`restoreRaw` (`GteGuard`, `MachineSnapshot`) carry the
  places; a save-state load puts each entry whose word it replaces on that word's
  pixel (`placeReplacedScreenEntries`), so a direct guest write never pairs with an old place. A body stores a vertex with `EmitMemory::storeVertex` and reads
  one back with `loadVertex`; over a `HostMemory` the destination word keeps the place until another
  write covers it, so scratch slots, queued pieces and packets carry it as long as each copy goes through
  `loadVertex`/`storeVertex`. A plain `mem_r32`/`mem_w32` copy, or a word carried through a local, drops the place
  without a report and the vertex draws on its word's pixel; nothing enforces the path. `loadVertex(address,
  word)` reads a vertex whose word the guest re-encoded (an outcode `SXY << 5 | bits`) at the place kept with it.
  Over guest memory only the word is stored: the guest's own arithmetic on SXY words cannot carry places, and the
  GP0 record draws the guest's words. An override computes a place only for a vertex it makes itself (a clip
  crossing, a split midpoint, a pull, a corner offset by a scaled size, a whole-pixel step with `steppedTo`, a
  lerped 2D point with `nearest`) and stores it through the same path; a local packet is a `gpu::PacketBuffer`.
  `PacketChainWalker` reads each packet's places with its words and `decodePacketPrimitive(PacketView)` gives a
  placed polygon, line or sprite vertex its offset from its whole pixel in `subX`/`subY`; that offset lies within
  two pixels either way, and a place farther off is a word the GPU wrapped, so that vertex keeps its whole pixel. The
  record tap (`Gp0RecordTap`) gives a real present's polygons, lines, poly-line points and sprites their places
  from the same words through the same decode, so a replay at `t = 1` draws the real present exactly.
  No place is matched by value. Every replay stores places the same way, so a real present and its
  in-betweens agree and a still object does not shift. A mesh can hold distinct vertices that close a gap only by
  rounding to one pixel (Crash 1's SVTX models, Spyro's part joins: two vertices half a pixel apart, both on one
  word); their own places open that gap above native scale. So once a record is sealed (`Gp0RecordTap::seal`) or
  assembled (`ReplayFrame`), `PlaceWeld` (`frame_record.*`) gives every polygon vertex of a primitive one site
  placed the mean place of all such vertices with its site, model and word, as the GPU's whole pixels draw them
  together. Vertices that round apart keep their own places, so a crack the console shows for a frame still shows,
  narrower. Above native scale the rasterizer draws a vertex at `whole * scale + floor(offset * scale)`; a
  line's pixels take the offset interpolated along it. At native scale every vertex keeps the guest's pixel. A
  sprite (GP0 0x60-0x7F) takes its origin's place the same way: above native scale its quad and the texel lookup
  move by `floor(offset * scale)` together, so the image slides without resampling (`addSprite`, `record.frag`).
Records carry no emission keys: a replay redraws the section, so nothing pairs packets. An interval the replay
does not draw (a menu, a load) shows S as the guest drew it at every present.

- **Owner ledger.** `OwnerLedger` (`core.owners`) holds one `u32` writer handle per main-RAM word, for diagnostics
  alone (draw-list reports, a draw-list cycle's writer), so it books only while the `owners` channel is on
  (`PSXPORT_DEBUG=owners`); off, every query answers no writer and a store costs one flag test. A writer is the
  innermost guest function (`GuestWriterLatch`, the shadow call stack the block-entry hook keeps), its block-entry
  PC, the dispatched entry and the image generation. Every store through `Core::mem_w*` binds its words to the
  running writer, so the last writer of a packet's command word owns it. Port writers name draws that reach GP0
  without a RAM packet: block DMA, MMIO GP0 and LoadImage. The OT walk stamps each node's first command word's
  writer (header + 4) on its entries. A savestate load clears the ledger.
- **One mode per interval.** The interval is replayed at every in-between or held at every present: the
  presenter replays the last present first, and a refusal at any of them holds all. A held present shows S
  as the guest drew it: a held in-between builds N's own present (no replayed record), so the record is planned and rastered once per interval and the `t = 1` present finds it applied.
  Where S is not N (a double-buffered title shows N-1 while N draws the other buffer), the displayed buffer's
  rect of N's image is still S's picture: S is the latest record that draws that buffer, and an undrawn write
  over it after S leaves no shown record.

- **Shown record.** A present shows the latest held drawing record with a primitive whose draw area is
  the displayed buffer (`drawAreaSpansBuffer`, the canvas rule): the newest drawing record on a
  single-buffered title, the one before it on a double-buffered one, however many empty records were
  sealed between them. A later record that wrote the displayed buffer (a clear, a fill, an upload, a copy
  elsewhere; a copy onto its own source writes nothing) makes that picture stale: the present is then the
  device's (`FramePresenter::shownRecord`). Records that drew nothing are not held, so their writes are
  kept as rects with their sequence until they are older than the oldest held drawing record
  (`holdUndrawnWrites`). The presenter remembers which record each present showed.
- **Cadence.** With the title's 60 fps on, a logic frame the guest holds for g >= 2 fields gets g presents one
  field apart (`FramePresenter::presentRecords`), so each vblank of a display at the field rate shows the guest a
  field further on; a one-field frame, or any frame with it off, gets one at `t = 1`. Present j shows the guest
  moment a constant latency L before its own field: `t = (j + d + n - L) / n`, where n is the fields between
  S''s and S's draw entries and d those from S's draw entry to this commit, both on the display-field clock
  (`Timing::displayField`, emulated hsyncs over lines per field). L stays as it was while the interval allows
  (`FramePresenter::intervalLatency`): it rises to `d + g - 1` so the last present lands on S, but never so far
  that the first present shows a moment already shown, and falls when the first present would show S' or a
  moment before it (`t <= 0`; S' has no in-between of its own, issue 0207). So every composed present shows the guest one field further on, a 2/3 alternation
  lands on thirds and halves, a steady cadence ends on S, and a long gap costs one repeat where L rises and one
  skip where it is forced down, never a run of repeats. A cut or a held interval resets L to `d + g - 1`. A
  composed present whose moment did not advance (the interval had fewer fields than presents) is counted as
  `stalled` in the run-end `records:` line. The `presentseq` debug channel logs each present as it is shown:
  host time, record shown (-1 for the displayed VRAM as it stands, with no record composed), from, `t`, n,
  fields, and the deadline it was scheduled for (`due`). With no record drawing the displayed buffer, S' unknown, or a
  record after S' missing or incomplete, the present is `t = 1`.
- **Base state.** The composed frame is drawn onto VRAM as it was before S: the image when S = N, the
  rasterizer's kept pre-state when S is the last applied record with entries. Each plane keeps one
  `before` copy, taken before every replayed record with entries; a record with no entries keeps it, a
  resync drops it. The VRAM image itself only ever advances by guest records, so a later frame that
  samples the display buffer reads the device's pixels, not a composed picture. The `t = 1` present
  draws the composed S, then brings the image to N without showing it; a record with nothing composed
  is shown through the image as before.

## Depth

Visibility is OT slot order by default, because games are designed around their OT: decals and shadows
win by being drawn later, skies sit in far slots, effects are sorted forward on purpose, and 2D draws
over 3D. A depth buffer applied to all of that is wrong. Native depth corrects only the coarse sort
between opaque world meshes, where a polygon's bucket says less than its pixels' real distance (a ledge
trim over Spyro's feet, a wall seam over the floor), and leaves everything else to the slot order.

- **Where depth comes from.** Each projection keeps its view depth beside its
  sub-pixel place (`GtePlace.z`: SZ3, at least H/2; `GteEngine::projectVertex`). `Gte::projected` maps it through the open
  `psx::cpu::DepthUnit`: SZ times `scale`, less `nearer`, in the title's common view units, 0 (unknown)
  when that is not in front of the eye. `scale` is derived from the draw site's own transform against the
  common one (Spyro 1: terrain views the camera word >> 2; a moby's translation is that view << 2 >>
  its position shift, times scale / 32; Spyro's centre is world minus camera, so 1/4; the far terrain
  pass works in world >> 4, so 4; a terrain grid point near the eye projects at 16x and the guest shifts its
  SZ back, so that projection names 1/16). `nearer` is the distance the guest itself sorts the draw nearer
  than it lies, read from the guest's own bin bias in bins of 32 view units: a moby's z step and Spyro's
  depth-bias byte are nearer, the far terrain pass's base (Spyro 1 0x40 bins) is farther, so the
  low-detail mesh never covers near terrain, as its slot never does. A guest draw whose translation a
  native site wrote takes its unit from that word: the site notes the TRZ word with a `NotedPlace.translation`
  (scale, nearer), an `LW` carries it in the GPR, and a guest `CTC2` of TRZ hands it to the GTE
  (`Gte::carryTranslation`, fed by `GuestExecutor`'s `cop2Transfer`), whose projections multiply it into the open
  unit until the next TRZ write; an untagged word or a host write carries nothing. Spyro 2/3's moby walk tags each
  render-list entry's centre z this way for the guest moby drawer, with the `slot` of its per-face buckets, which
  each projection's `back` gains, and the entry's address as its `model`, which each projection's place carries
  (`GtePlace.model`) into the packet's vertices. A producer's computed vertex (a split midpoint, a resplit) carries `screenBlendDepth`
  of its sources: 1/z is linear on screen.
- **Sort-back.** A draw site may also say how far back the guest sorts a polygon beyond its depth
  (`GtePlace.back`, view units). Spyro's terrain bins a polygon by its depth sum plus the draw word's bias
  (`guest_terrain_polygon.h:polygonBin`); its producers set each vertex's `back` to that bias
  (`sortedBack`, bins of 32 view units). Only the depth the polygon leaves for later draws lies back by it;
  the polygon itself tests at its true depth (How it draws).
- **Face sort.** A guest drawer that buckets each face by its summed SZ less a bias in its face word
  (`psx::cpu::FaceSort`, `VertexPlaces::sortFaces`) names its function, the `LW` opcode that reads each face
  word, its bin and the face word's bias in slots. That load opens the face (`VertexPlaces::faceLoaded`, from
  `GuestExecutor`'s load path behind a one-bit opcode prefilter); each vertex word the drawer then loads
  back from where it projected it and stores into the packet is noted that many slots nearer (a slot: `bin` plus
  the vertex's `back`) and its `back` that much farther, so the face tests where the guest sorts it and leaves
  its own depth. Spyro 2/3's moby drawer, `lw $s0, 4($fp)`.
- **Who keeps it.** Over host memory the place travels with the word (`HostMemory`). Over guest
  memory `psx::cpu::VertexPlaces` (`Core::vertexPlaces`, PGXP's memory shadow: one flat table over main RAM and
  the scratchpad, allocated by the first note) keeps each vertex word's place (sub-pixel x and y, view depth,
  sort-back) and the function that placed it, while the address still holds that word; a bit per word says which are placed, so
  a load or store of any other word tests one bit. A guest `SWC2` of an SXY
  entry notes the GTE's place under the enclosing guest function (`GuestWriterLatch`, which also holds a function
  the host enters without a `jal`: `dispatchGuest`, `callOriginal` and the resumes push it for the call's extent); `MFC2` of an SXY entry and
  `LW` of a placed word carry the place in the GPR, and `SW` of that GPR while it still holds the word notes it at
  the new address; `MTC2` of that GPR or `LWC2` of a placed word into an SXY entry puts the place and its site on
  the entry, and a `SWC2` of it notes that site rather than the enclosing function's, as `SW` does; so a drawer that moves its vertices through the GTE (NCLIP, then `SWC2` into the packet: Spider-Man 1's
  `0x8007C4D8`) keeps every vertex's place (`ExecutorState::moveToGte`/`loadToGte`; `GuestExecutor` feeds all of
  these as it executes each instruction). A native
  override's `EmitMemory::storeVertex` notes its place under the override's entry (`Core::active_native_address`).
  Every guest store (`Core::bookStore`) forgets the words it touches, so a later writer of the same word, a reused
  packet buffer included, never inherits a stale place; a replay's stores forget too. Every change to the table
  inside a replay (notes, forgets, carried registers) goes back with its stores (`WriteRollback`), and
  `GuestRedraw` puts the writer latch back, so a replay leaves places and attribution as it found them. The table tracks while presents draw places (ires above 1 or the depth setting on,
  `RenderState::presentRecord`); off it is released. The OT walk passes each command word's place in
  `Gp0Origin.place`, and the tap gives each polygon vertex its place (`applyPlace`: depth, `back`, and the
  sub-pixel offset when within two pixels of its word) and the primitive the `site` that placed every vertex. A
  replay's capture reads the same places through `EmitMemory::readPlaces` and each packet's site through
  `EmitMemory::placingSite`, so in-betweens carry sub-pixel places, depth and site as real frames do. A vertex the
  guest computes on the CPU from SXY words has no place and draws on its whole pixel, as under PGXP.
- **Which primitives test.** `Core::depthTest` (`psx::present::DepthTest`) holds the draw functions a title
  marks by guest entry (a guest function, or a native override's entry), each with its `DepthMark` (order and bin):
  opaque world 3D (terrain, mobys, the player model), and a 2D fill placed at the depth of the world plane it
  covers (a portal opening: the plane through its projected outline, psx-spyro issue 0224); never HUD, sky,
  translucent, decal or shadow draws. A primitive tests when it is a polygon, opaque, its `site` is a marked
  function and every vertex has depth > 0; a draw site that projects with no view depth (a HUD model, `DepthUnit`
  scale 0) leaves its vertices at 0 and draws in slot order. `Polygon` (a mesh the guest sorts per polygon: Spyro 1
  terrain, Spyro 2/3's terrain and player drawers, the latter bucketing each face by its summed SZ) tests and writes
  per polygon, with the mark's `bin`: the depth one slot of the guest's sort spans (Spyro terrain: 32 view units; the
  Spyro 2/3 player buckets: 4). `Object` (a model the guest sorts into one slot, its parts painter-ordered: a horn base over a
  crest) follows the guest's own rule for a model: nothing the slot order drew before it covers it, so it draws
  over that scene in its own order without testing, and writes its depth, so what the slot order puts after it (a
  ledge trim in a nearer bin) is tested against it. `Model` (a model whose parts the guest paints in its own
  bucket order, Spyro 2/3's moby drawer, named per polygon by its vertices' one `model`) tests each part against
  everything drawn before it except its own model's parts, which it paints over in order: its own order stands,
  nearer scenery and other models drawn before it still hide it, whatever lies between its parts in the record.
  Each part leaves the nearer of its depth moved back by `back` and the depth already there, so a part that lost
  to nearer terrain leaves that terrain's depth. A `Model` polygon whose vertices name no model or two draws in
  slot order. `Tested` marks a draw that only reads depth, translucent or not: it draws where nothing that wrote depth
  before it is nearer (Tomba! 2's own sea, whose small tiles the slot order put over or under a cliff's long triangles
  by the camera's angle). `DepthTest::testsGlass` gives the translucent polygons of an opaque draw's mark the same (Toy Story 2's
  visor and window panes): they are hidden by what lies nearer and textured straight.
- **Contact within the sort's resolution.** Surfaces that touch within one bin are ordered by the slot
  order, as retail orders them: a later `Polygon` loses only where its true depth lies farther than the
  depth there, and the depth a `Polygon` leaves is its own moved back by its `bin` and its `back`. So the
  Peace Keepers fairy pad's buried skirt stays under the sand drawn after it, and the Toasty start plinth's
  skirt, sorted after the grass by the grass's bias, stays over it (psx-spyro issue 0233). An `Object`
  leaves its true depth: a terrain polygon after it beside Spyro's toes still loses to them. Not expressed: an
  unmarked or `Object` draw over nearer terrain that the slot order then hides with a later, farther polygon
  stays visible, because that polygon loses to the nearer terrain's depth (a Stone Hill tree's trunk base over a
  grass hill, psx-spyro issue 0233).
- **Fade of one model.** `DepthTest::fadeModel(model, share)` thins one model's polygons in the same dither at any distance (a
  character the camera stands in); a title names the model with `DepthUnit`'s `model` around its draw, and `showModels` ends it.
- **Fade at the end of the draw distance.** `DepthTest::fadeOut(from, to)` thins the `Polygon` draws out in a dither pattern between two
  view depths, and `fades(function)` adds a draw that tests no depth. Toy Story 2 ends its draw distance with it (its plan 0104). A thinning
  polygon only reads depth, since a dropped pixel must hide nothing.
- **How it draws.** A tested polygon's op carries `kOpDepthTest`, and an `Object` polygon's also
  `kOpDepthObject`. The planner takes each triangle's 1/z plane over native coordinates (`depthPlane`), evaluates it
  at each drawn triangle's corners (`RecordShape::depths`) and stores the polygon's bin plus its `back` in the
  shape's `param`. The drawn corners are whole target pixels, so a triangle under 8 target pixels high takes the plane
  through its drawn corners instead: its own is so steep that the rounding carried its depth past its vertices', and
  an edge-on side showed through the face in front of it (psx-tomba issue 0147); `record.vert` passes the 1/z as
  clip-space depth, so the hardware interpolates and tests it: nearer is larger, the tests are GREATER_OR_EQUAL,
  depth clamps rather than clips (z under 1 tests as 1), and the target is D32S8 (D24S8 where the GPU lacks it).
  Only the mark variant of `record.frag` (`RECORD_DEPTH_MARK`) writes depth: `1/(z + param)` from its
  interpolated 1/z. Every other depth-tested draw runs the plain shader and keeps early depth testing. A plane's
  depth (cleared to 0) and stencil clear on its first pass of each record. The test and the depth it leaves
  differ, which one fixed-function test cannot do, so the planner splits tested `Polygon` ops into depth
  groups (`RecordPlanner::Builder::depthGroup`): a group's ops cover no sample twice, and the next op
  that would starts a new group, whose number its op's entry in `RecordRasterPlan::depthRuns` holds, so two groups
  never share a run even where one has no shape in a plane between the other's. A group draws twice in its pass: GREATER_OR_EQUAL
  with no depth write, its colour where it passes and stencil 1 there; then ALWAYS with depth write and no
  colour where stencil is 1, writing the moved-back depth and clearing the stencil. Its tests draw first and its marks
  follow, one draw over each contiguous stretch of its shapes, before a sync, the next group, an `Object` or `Model`
  run or the pass end (`RecordRasterizer::drawShapes`): its members share no sample, and a slot run touches neither
  depth nor stencil. The stencil's high bit is
  that pass mark; its low seven bits name the `Model` whose depth a pixel holds, 0 for any other. A `Model` op
  (`kOpDepthModel`) carries its model as a stencil id in its `depthRuns` entry (1..127 by first appearance in
  the record, `RecordPlanner::Builder::modelId`; the 128th model shares the first's id, which makes their shared
  pixels paint in slot order). A run of one model's ops draws four times: LESS_OR_EQUAL where the id is not its
  own and ALWAYS where it is, both with colour, no depth write and the pass mark; then where marked, no colour,
  LESS_OR_EQUAL with depth write of the moved-back depth, naming its id where the write lands; then clearing the
  mark. A tested `Polygon` that passes and an `Object` clear the id. An `Object` run draws
  ALWAYS with writes, so its last-drawn part's depth is the one kept, as its colour is; every other run uses
  the plain shader with ALWAYS and no write, in the same OT order, so marked and unmarked draws interleave
  exactly as the slot order says. A pass with none uses the pipeline with no depth target. Overlap is
  judged on the placed triangles (`TriangleGroup`): their corners on the GPU's 1/256 sub-pixel grid, and a
  separating edge with every corner of the other triangle a sub-pixel past its line, or one of its own corners.
  Interiors that meet start a new group, so two members never share a sample at any S.
- **Interpolation.** In-betweens re-run the title's draw (a replay), so depth is re-projected with the
  vertex and captured with its word; there is no separate depth lerp.
- **Off.** The `depth` setting (default on, `PSXPORT_DEPTH`, in no menu: plan 0321) off passes no policy: no
  op tests, so no plane is written and the planner and rasterizer take the slot-order path unchanged.
  Off is the
  slot-order record picture, which is not the device picture: at 4:3, ires 1, one Toasty portal frame's
  record and device VRAM (same run, same frame) differ in 1,252 of 122,880 pixels by more than 8
  levels, scattered along edges, none in the portal sky (psx-spyro issue 0224).
- **Perspective textures.** The `perspective` setting (default on, `PSXPORT_PERSPECTIVE`, in no
  menu) textures each depth-tested triangle perspective-correct instead of the
  console's affine walk, which warps textures across large near polygons. The planner gives each corner the texel
  its unclipped triangle's vertices give it weighted by their 1/z from the depth plane (`RecordShape::perspective`);
  record.vert interpolates u/z, v/z and 1/z on screen and record.frag divides. Untested polygons, sprites and rects
  keep the affine walk; off divides by 1, so the picture is unchanged.
- **Steady vertices.** The `steady_vertices` setting (default on, `PSXPORT_STEADY_VERTICES`, in no menu)
  places each RTPS/RTPT vertex at its view position before the GTE truncates it to whole units (IR1, IR2, the Z FIFO),
  so a vertex no longer steps by up to H/z native pixels as the camera turns. Beetle's `TransformXY` takes that
  position from `MultiplyMatrixByVector_PT` while the bound `GteRegs::exactPlaces` is set; guest-visible registers
  are unchanged. `FramePresenter::commitSealed` sets it from the setting for the replays and the frames after. Off
  places from IR as before. Spyro 1 at the Artisans start, turning: edges move 1 to 2 pixels at 8x against off.
- **Sky shade.** A title draws a sky the host shades per pixel by inserting a `present::SkyShade` before its
  polygons as host GP0 words (`gpu::SkyShadeWords::gp0`): NOPs to the device (opcode 0, tagged 0x5B then 0xA5 in
  bits 16-23), which the record tap and the replay's packet decoder both turn back into a `SkyShade` entry, so a
  redraw's in-between carries its own blended camera. The planner draws the entry's next `polygons` polygons as
  `Sky` ops (every row, opaque, no depth) holding the shade in their words (`RecordSkyField`), and record.frag's
  `RECORD_SKY` variant shades each pixel along its view ray: the horizon-to-zenith gradient (rising from the
  shade's horizon dip) and the sun's disc and glow, then the record's clouds over it, then an ordered dither into 15
  bits. The clouds are a `present::SkyScene` (`gpu::HostEntryWords::skyScene`, tag 0x5F; the record's last one holds,
  `RecordRasterPlan::sky`, Params `skyPuffs`/`skySlots`): up to `SkyScene::kPuffs` puffs, each a slot the title
  places (base centre, heading, base height) and sizes (height, width over height) in sky space, with a kind and a
  seed it keys to the slot, never to draw order. The shader builds the cloud from the seed. A cumulus is 28 lobes
  (spheres in units of its height): a base row its flat base cuts, under a crown of lobes of many sizes beneath a
  billowing top, tallest at a seeded peak. An altocumulus is the same 28 lobes as a row of four small
  flat cloudlets, each its own seeded place, height and size, a seeded few left out. A puff is a volume met analytically along the ray (no march): its optical depth is the
  deepest lobe's chord plus a share of the rest, each lobe dense to near its rim and the density rising from zero
  over the base's first 6% of its height, so only the very rim and the base soften; an altocumulus is thinner. A puff is lit at its entry point by the sun through it the same
  way (soft self-shadowing, with a slower second falloff for the light scattered on through it) on blended lobe
  normals, plus the sky's light: white with the sky's tint on the crown, the sky's own blue on the base, and a glow
  on its thin edges toward the sun; an altocumulus, farther, fades a fifth of the way to the sky behind it. The nearest two puffs a ray meets in
  front of the sea are composited, the farther first. `ParamsUniform` is asserted within the 4 KiB of a uniform
  block SDL's Vulkan backend binds (`MAX_UBO_SECTION_SIZE`); past it the shader reads zero. Below the horizon, when the scene has a sea, the ray meets the
  sea at sky height 0 under the eye, a sphere whose horizon lies the shade's dip below level (`horizonDip`; a plane
  at 0), so a title whose painted horizon stood below level keeps its sky's room: its colour by distance (near to
  deep, then hazing into the horizon), up to `SkyScene::kWaves` waves' slopes changing the sky's Fresnel reflection
  about the smooth sea's, so the mean stays the colour the title draws near the eye, and the sun's glint. Each wave
  fades to its mean where its phase would turn more than about half a radian a pixel, measured from the sea points
  of the rays one target pixel across and down, so no wave aliases at any scale; the slope variance it loses widens
  the glint's lobe at the same energy. Cost: no CPU per pixel; on the GPU one bound test per puff per sky pixel and
  where a bound is met, a puff's 28 lobes made once and passed over three times (view, sun, normal), three sea intersections, eight waves and two gradient
  lookups per sea pixel; the scene is one 857-word host packet a draw. Check: Tomba 2 A00 under
  `PSXPORT_TOMBA2_SEA_AND_SKY=1`, the start entry walking
  left to the cliff (psx-tomba plan 0061).
- **Surface shade.** A title draws a level or gently sloped surface (water) the host shades per pixel: one
  `present::SurfaceScene` a walk (the GTE camera, three waves' amplitude, wave numbers and phase, the slope light,
  the caustic tile, its drift origin and fade), then a `present::SurfacePolygon` (one plane per triangle as the GPU
  splits a quad, the own and caustic shares, and the caustic tile in its texture page) before each surface packet, as host GP0 NOP words
  (`gpu::HostEntryWords`, tags 0x5D and 0x5E). The planner marks the polygon's triangle ops `kOpSurface` with the plane
  in their words (Full variant); record.frag casts the pixel's view ray onto the plane, steps once toward the swelled
  surface (pinned to the rim by the polygon's shade), lights the shade by the swell's slope, and sums the polygon's own
  texel and the caustic tile repeated on world x and z (faded where the tile spans few pixels) through the op's own
  blend, so each record stays one packet. Phase and drift come from the title's replay clock and the camera from the
  redraw, so in-betweens move smoothly. The scene also carries up to `SurfaceScene::kRipples` ripples (world x, z, age in
  ticks, amplitude) and one ring shape (wave number, speed, decay over age and behind the front): damped circular waves
  added to the swell where the title saw something meet the water. Check: Tomba 2 better water (psx-tomba plan 0075).
- **Cost.** On: one multiply per projected vertex read, one table write per stored vertex, one table
  check per guest store, one extra op per tested triangle, and per tested `Polygon` op a separating-edge test of
  its triangles against the open group's whose bounds they meet (`grouped_`); per depth group two draws and two
  pipeline binds. Off: an
  inline range test per store and an early return per stored vertex. A title or op that marks nothing pays no op
  words, no groups and no shape depths. Nothing per pixel on the CPU. Placed-triangle groups in place of native
  rows (`PSXPORT_DEBUG=perf`, judgement settings, unpaced): the Spyro 3 boot's present phase p50 125.8 to 112.2
  Minsn per logic frame with about 75 to 27 depth groups per record, the Tomba! 2 town's 96.5 to 66.6. Spyro 2
  Glimmer (`warp 0/1/0`, Up and Left held 1500 fields after a 1500-field arrival, Spyro running, fps60, judgement
  settings, unpaced, whole process), before them: 279.2 G on, 259.2 G off (+7.7%), terrain, Spyro and `Model` mobys
  together.
- **Check it.** Spyro 1, Toasty portal (`warp Artisans/Toasty/portal`): the rock wall meets the floor along its
  real intersection with depth on; `PSXPORT_DEPTH=0` shows the wall's slot-order overlap. Spyro,
  his toes, horns and crest draw the same with depth on and off. At the Toasty start (`warp 0/4/0`) the
  plinth keeps its skirt over the grass. At the Artisans fountain
  (`warp Artisans/Artisans/dragon 4`) the sunk pedestal keeps its rim, the pond's stepping disks meet the water at the waterline, and no far-pass river shows
  through the wall in the 16:9 margin (psx-spyro issue 0223).

Planned effects, all reading those attributes: dynamic lighting, vertex smoothing
(normals averaged across shared vertices) and SSAO. They are chosen by preset (off, low, high), not
per-effect knobs, and every preset leaves the 4:3 oracle picture reachable by turning effects off.
The current SSAO, shadow and light mods are removed, not migrated.

## Shadows

A title casts shadows from a light (`present::ShadowAim`), either from meshes it places or by drawing its scene a
second time from that light.

- **Placed meshes.** Before each draw, `ReplayFrame::castShadows` asks the title's `scene`: the light's camera (its
  rotation and translation; world to the light's view) and what stands still, such as the area's world. The scene is
  made current, and the draw that follows (the real one or an in-between's replay) adds what it dispatches through
  `ShadowScenes::place`, each a `ShadowMesh` at its world rotation and translation. No guest code runs for shadows, and
  in-betweens place their casters at their own blended pose. `RecordShadowMap` keeps each mesh in one storage buffer
  while a scene holds it (uploaded once, laid out again only when the buffer fills) and draws one placement a draw,
  its rows the light's rotation times the placement's. Casters must stand ahead of the light's eye. Tomba 2 casts
  this way (psx-tomba plan 0073).
- **Light draw.** Spyro 1 still casts this way, until it places meshes too. Before each draw, `ReplayFrame::castShadows` runs the title's draw section once more, at the same
  t, inside a nested `GuestRedraw`. It runs before the real draw and before every in-between, with fps60 on or off.
  The title's `aim` writes the camera inputs its draw reads so the section draws from the light, and returns that
  camera and the shadow strength. Under `ShadowScenes::Lighting` the title's host producers that light or shade the
  picture (sky, sea) draw nothing. The capture is decoded with a default draw state, so the casters
  (`shadowCasters`: opaque polygons whose vertices all have view depth) are in drawing coordinates, less each
  primitive's draw offset. A caster's depth is its true depth, `depth + nearer`.
- **Scene id.** The scene is stored in `Core::shadowScenes` (the 16 newest are kept) and made current. The title's
  real draw names it in its record with a host GP0 NOP entry (`gpu::HostEntryWords::shadowScene`) that also carries
  the camera it draws through. The decode adds the draw offset to that camera's centre.
- **True depth.** A vertex's `depth` is its sort depth: the GTE place's `z` less the sort bias its draw site and face
  took off it. `GtePlace::nearer` carries that bias (`Gte::projected`, `VertexPlaces::inFace`), all of the point's
  depth when the bias left `z` at 0, and follows the place into `RecordVertex::nearer`. Shadows compare true depths:
  each triangle's `RecordShape::depths[3]` carries its nearer, and `record.vert` hands `shadowed()` the true 1/z
  (`v_trueDepth`).
- **Receivers.** The planner flags each depth-tested triangle after that entry with `kOpShadow` when its three
  vertices share a nearer, so its true 1/z is a plane on screen.
  `render::RecordShadowMap` draws the casters into an R32F 2048x1536 map that looks along the light camera's view
  axis with parallel rays, as a sun's: each caster corner goes from its place and true depth to the light's view
  position, and the map keeps the nearest depth along the axis. The light's rotation is fixed while its direction is,
  so view x and y less the camera's translation are world places; the map's texels lie on a grid of them
  (`ShadowLight::reach` across half its width) and its corner on whole texels nearest the camera's axis. Where the
  light's camera stands along the axis only picks which casters its draw keeps: a still caster's shadow stays put as
  the camera moves (issue psx-tomba 0092). The map is redrawn only when the scene changes. `record.frag` `shadowed()`
  takes a pixel's view position from its true 1/z and place. It moves the position into the light's view through the
  two cameras (the view's rotation inverted, not transposed: a title's projection matrix may scale a row) and
  compares its depth against the map with 3x3 PCF, a caster shading it when it stands 1.2% of the depth nearer the
  light, then keeps `1 - strength * covered / 9` of the colour, dithered.
  A surface steeper to the light than `ShadowLight::grazing` takes no shadow, from full at half that slope (a low sun's
  map otherwise smudges distant hills); 0 leaves every surface its shadow. Ground cover (`kOpStanding`) takes it at any
  slope. `ShadowLight::behind` keeps casters and receivers that far behind the light's camera, for a title that places
  its casters whole. `DepthTest::mark(..., shadowed = false)` keeps shadows off a draw that is no surface of the place (a
  view through a portal). Issues psx-spyro 0269, 0270, 0272.
- **Cost.** Placed meshes, Tomba 2 in the town (`s2.state`, walking, fps60, 8x): whole frame 293.6 to 297.8 Minsn
  per logic frame (+1.4%), 176 more draws and 7.7k more triangles a present, the map 0.013 ms of GPU time a present and
  the record draw 1.48 to 1.54 ms. The light draw it replaced cost 277 to 369 there. The light draw is a second guest
  draw per logic frame and per in-between. Tomba 2 at the seaside
  (400 frames, fps60, 8x): replay CPU p50 21.8 to 40.9 Minsn per logic frame, whole frame 125.8 to 146.8 (+17%).
  The GPU gains one render pass per present (2 to 3), about 480 more triangles and 24 KiB more upload. Spyro 1 at
  the Artisans start (400 frames from one state, fps60, 8x, p99): replay 42.2 to 94.0 Minsn per logic frame, whole
  frame 197 to 248 (+26%); 6.0k to 7.7k triangles per present.
- **Check it.** Tomba 2 at the seaside start with `sea_and_sky` and `sun_shadows` on: the boat, the fences and Tomba
  cast short shadows under the high sun; walking past the hut, a fence's shadow keeps its place beside the fence.
  Spyro 1 at the Artisans start with
  `real_shadows` on: Spyro and the fences cast long shadows on the grass and Spyro's lands on a fence beside him.
  Off draws nothing new: no scene entry, no `kOpShadow`.

## Smooth geometry

The `smooth_geometry` setting (Mods, Graphics menu "Smooth Geometry", `PSXPORT_SMOOTH_GEOMETRY`, default off; plan
0223) draws the faceted low-poly models as curved PN-AEN triangles, in the one record path, for every title with no
title code.

- **Inputs.** Each projection's place keeps the projection that made it (`GtePlace::focal`, `centreX`, `centreY`: H
  and OFX, OFY at the RTPS/RTPT), and the tap gives it to the vertex in VRAM space (`RecordVertex::focal`, centre
  moved by the draw offset). A vertex's view position is its unrounded place less the centre, over focal, times its
  true depth (`depth + nearer`); a draw site's depth unit scales all three alike, which the curve does not see.
- **Mesh.** `gpu::RecordSmoothing` (`record_smooth.*`) welds a record's opaque 3D polygons by model and vertex word
  (as `PlaceWeld` does, depths within 2% of each other, the same projection), across draw sites (a title's quad and
  triangle loops draw one model) and texture seams (PN-AEN: an edge's texels may differ, its curve is the faces'
  shared one), faces oriented to the eye. A corner's normal is its faces' within the crease angle (`smooth_crease`,
  degrees, default 65); an edge whose two faces turn further, or that three faces share, is straight. A smooth edge's
  two control points are its faces' tangent thirds averaged (PN-AEN), computed once for both faces. An open edge (one
  face) curves only outward on screen: it may meet a face that did not weld (another model, a T-junction), and an
  inward curve would open a crack there. A control point that falls inside goes back onto the chord, so an edge's curve
  changes by degrees as the view turns and an in-between never bends an edge its real frame draws straight. Excluded: 2D, semi-transparent and mask-tested draws, UI and outline text,
  title-placed vertices, vertices with no projection, and the title's world mesh: a draw it marks
  `DepthOrder::Polygon` for native depth (Tomba! 2's ground loop and world objects, Spyro's terrain). The game's
  collision is that mesh's flat polygons, so a curve there sank feet and shadows into the ground and opened the sky
  through Tomba! 2's leaf canopies (psxport issue 0234); its characters and props (`Model`, `Object` or unmarked
  draws) still round.
- **Plan.** `RecordPlanner` asks each triangle's patch. Each edge is cut into `ceil(sqrt(bulge / 0.25))` segments (its
  control points' projected distance off the chord at the plan's scale, at most `kSmoothMaxLevel` 6), so the chord
  error stays under a quarter target pixel; a straight edge is never cut. A triangle with no cut edge draws as it
  always did (crates, walls, terrain on its plane). Otherwise it is a `kShapeSmooth` shape with a `RecordPatch`
  (view-space control points, projection to the plane's target pixels, segments): uncut and unclipped, its
  interpolants and depth set up as the uncut triangle's, its bounds the hull of its projected control points, clipped
  to its draw area, which its draw scissors (`RecordRasterPlan::patchScissors`). Depth groups and blend tests place
  it as its flat triangle.
- **Draw.** A run of smooth shapes is one draw at the run's highest level L, `3 L^2` vertices a shape
  (`TargetUniform::smoothVertices`); `record.vert` puts each grid point on the cubic and projects it. A point on an
  edge lands on one of that edge's own segments and is evaluated from its lower welded vertex, so both faces of a
  welded edge place it bit for bit and the edge has no T-junction or crack. Colour and texels at a point are the flat
  triangle's at the point it rose from (corners weighted by share over depth), so a flat patch draws the triangle's
  own interpolants; depth is the curved point's, less its corners' sort bias.
- **Depth, shadows, in-betweens.** Depth-tested patches test and write the curved depth. A receiver (`kOpShadow`)
  shades from the curved point's true depth; casters stay the flat meshes (`ShadowScenes`, the light draw).
  In-betweens plan their replayed records through the same path, so they are smoothed alike.
- **Cost.** `[perf] gpu smooth triangles` counts each patch's L^2 per present: Tomba! 2's town goes from 2.1k
  triangles a present to 21k (20k smooth), Spyro's Artisans from 4.2k to 58k; draws go 283 to 439 and 371 to 943 (a
  smooth run draws apart, per scissor). The CPU builds the mesh once a plan, linear in the record's polygons and never
  in ires: about 1.8k polygons a plan, the render thread's instructions a logic frame rise 7M on Tomba! 2 (one plan)
  and 18M on Spyro (two, its in-between too), mostly the weld, the edge sort and placing the patches.
- **Off.** With the setting off the planner asks no patch, `smoothVertices` is 0 and a triangle shape keeps its six
  vertices and arithmetic, so the picture is the flat path's: checked 2026-12-15 on Tomba! 2's town and Spyro's
  Artisans (ires 0, fps60, 3840x2160, frame 90), three runs each byte-identical, before and after issue 0234's rule.

## Ground cover

A title's static triangles standing on its world (Spyro's added grass, psx-spyro plan more-vegetation) are built in
immutable pieces and kept on the GPU; each draw costs the CPU its cells and runs, never its triangles.

- **Mesh.** A `present::GroundCover` is one piece, never changed once shared; it holds `CoverTriangle`s (world
  corners, each a base and a rise, colour and texel, a texture group and an anchor). A corner stands at `base + rise * grown`, `grown` running from 1 at the triangle's
  `whole` share of the view's reach (eye to anchor) to 0 at its `gone` share, where the triangle is not drawn.
  A title builds pieces as it needs them (Spyro: the cells newly within reach of a draw are one piece) and drops a piece
  when no cell of it is needed. `render::RecordCover` keeps the pieces in one storage buffer until no record holds
  them: a piece new to it is appended and uploaded alone, and only when the new ones do not fit is every piece the plan
  draws laid out again from the start, so a level's cover is never uploaded whole.
- **View.** Per draw the title stores a `CoverView` in `Core::coverViews` (`SceneRing`, the 16 newest kept, as
  `ShadowScenes`): the camera it drew through (a `SceneCamera` in drawing coordinates), the eye and reach, the nearest
  view depth a corner may lie at, and the cells it draws from (each a range of one of the pieces it names, `covers`), farthest
  first. In-betweens store their own, so cover moves with the blended camera.
- **Entries.** The title links a `CoverScene` (`gpu::HostEntryWords::coverScene`) where the walk meets its deepest run,
  followed by one template GT3 per texture group: a point (no area) carrying the group's texture page, CLUT and the
  texels its triangles span, so the record tap captures the CLUT and the planner makes the group's op from it; the
  templates draw nothing. Then a `CoverRun` after each ordering-table bin anchor it draws in: the cells it may draw from
  and the view depths `[near, far)` its triangles' first corners must lie at, and a screen bound.
- **A model among it.** A title that sorts its player nearer than he lies (Spyro's depth bias) marks him
  `DepthTest::standsAmidCover` and links a `CoverRun` with `tested` after him: its blades are drawn again only over his
  pixels (stencil `gpu::kAmidCoverId`), where they are no farther than his own biased depth (`CoverView::nearer`), and
  leave no depth (issue psx-spyro 0271).
- **Plan.** The planner draws a run as one `kShapeCover` shape on each plane its bound reaches (clipped to the draw
  area; the shape's rect is the scissor) and commits it like a primitive: its groups' ops follow each other, its reads
  are the templates' texels, its writes the bound. A run in a depth-tested record draws as an Object (the template's
  `DepthTest` mark): over what the slot order drew before it, leaving its depth.
- **Draw.** `render::RecordCover` uploads, per plan, each view's cells and one draw record per `kShapeCover` shape
  (its view's camera, the map to its plane's pixels, its run's depths and cells, its first op), numbering the shapes'
  candidate triangles on through each plane, so consecutive cover shapes in a pass are one draw, scissored to the union
  of their bounds (exact: a run's bound holds every triangle it draws). `cover.vert` draws three vertices a candidate
  triangle, finds its shape's draw and then its cell by binary searches, fades and projects its corners through the
  view, and collapses a triangle whose first corner lies outside the shape's depths, whose corner lies nearer than the
  view's nearest, or that faded out. Otherwise it gives `record.frag` what `record.vert` gives a record triangle (its
  group's op, perspective-correct texels, Gouraud colour, 1/z depth). A depth group's marks are held across a cover
  draw, which tests no depth and, as an Object, zeroes the stencil where it writes its depth, so the marks leave what a
  flush before it would have; `record.vert` collapses the cover shapes a mark draw spans. Its GPU work counts its
  candidate triangles.
- **Cost.** Spyro 1 Stone Hill (`warp 0/1/0`, 2,500 steps, fps60, 8x, two runs a side, identical within a side), grass
  on against off: present phase 169.1 G against 166.3 G (+1.7%; it was 199.3 G placing blades on the CPU), render
  thread 141.5 G against 125.2 G (+13%; 151.1 G drawing each run alone with a mark flush before it, 182.5 G on the
  CPU), GPU draws p99 855 against 535 (1,167 before), candidate triangles p99 393 k. What is left is about two draws
  and two pipeline switches a cover draw, inherent while blades keep their bins: Spyro's terrain draws as a depth group
  (`groupTest`), so the cover's Object pipeline goes in and the group's comes back for the bins after it, and SDL's
  Vulkan backend writes every descriptor set again after each switch. At 1x the render thread is 2% lower than at 8x
  (138.6 G), the planner's in-pass syncs falling with the scale, as before this change (148.2 G against 151.1 G).

## Widescreen

The guest projection is widened through `GuestWidescreenProjection` (Vagrant Story widens its
canvas, never `H`). Guest 2D is presented as-is, centred; a HUD element moves only when a title
producer anchors it (`anchorHudElement`, `hud_anchor_packets.h`: the packets one drawer took from the pool move to
the drawn picture's edge on their side of the centre column through `HostPackets::moveX`). The margins show whatever the widened projection draws there. 4:3 stays
oracle-exact: every widening is gated on the configured aspect.

On the record path `psx::present::latchRecordDisplay` turns the title's aspect into a margin M per side
for the displayed rect. `RenderState::buildDisplay` latches it once per present, before the present is sized, announced
or drawn, so every reader of `guestDisplay.plan()` sees this present's plan. A title's guest projection plan there keeps the retail centre and draw width
(`projectionCenterX`, `guestDrawWidth`): the canvas, not a wider draw area, holds the margins, and the
title widens only what it culls. `RecordRasterizer` keeps a canvas per displayed buffer (at most two, the
least recently shown is dropped; a widening or width change retires both, a split change or a height difference between the two buffers does not; one over rows a new one takes goes): the rows
the title's frames draw, which the displayed ones are part of (`gpu::canvasHolds`, `gpu::canvasRowsDrawn`: at most one
field's rows, so buffers stacked in VRAM never share a canvas), plus a reach of 2M columns each side, at scale, cleared and seeded from the image when made; a resync reseeds only the buffer's columns.
Each `FrameRecord` carries its windows (`FrameRecord::windows`, `RecordWindows`): `FramePresenter::commit` stamps
`present::frameWindows` at the seal, and a replayed in-between stamps its own inside the replay. `frameWindows` asks the
title's `GuestWidescreenProjection::pictureBeyondBuffer` how far the sealed frame's view reaches beyond the buffer on each
side and how much of that holds picture (both unbounded by default), and `fitWindows` (`horizontal_margins.h`, the one
rule) fits it to the widening. The view window is the whole widening (its sides sum to 2M): a side whose view runs short
gives its columns to the other (`fitMargins`), and a view short on both sides is centred. The drawn window is the part
of the view the picture covers. A record plans into its drawn window; a canvas it drew keeps both windows, and a present
shows the view window of the record that last drew the canvas at a fixed size on the sink, with the columns outside its
drawn window black (`RecordPicture::drawn`, `PresentInputs::drawn_x/drawn_w`, `present.frag` `cols`). A side that cannot
be filled is therefore pillarboxed in place: the picture moves on the sink only with the view. Copies are limited to
the drawn windows before and after the record (Mega Man X4 at a camera bound and at a far layer's map end,
psx-mega-man-x4 issue 0044). Each record entry is planned once per plane:

- A canvas is shaded only in its margins. Its buffer's columns stay in the image and are never copied in: the present
  reads them there (`RecordPicture::interior`, `PresentPlan::inner`, `present.frag` `u_inner`), a capture of the canvas
  takes them from the image, and a record shot copies them in first (`RecordRasterizer::download`). The canvas's
  before, in-between and snapshot copies take only its margin strips (`copiedStrips`). So each pixel is shaded once and
  copied only where a later read needs it (psxport issue 0230).
- A primitive whose draw area spans the buffer's columns (x range equal, rows inside the buffer; a title may inset its rows) draws into the
  canvas's margins, its x clip widened to the record's window (`planeClips`, two clips, one a side). Any other
  primitive reaches the canvas only through the image.
  Inside VRAM's columns a canvas plots as the device does; past them (left of 0, right of 1023) it plots the
  unwrapped position, where the device's 11-bit x would wrap, so a buffer at column 704 keeps its right margin
  (`coveredColumns`, `record.frag`, `addSprite`, `addLine`; psx-tomba Tomba 1 field foliage).
- A fill spanning the buffer's columns also fills the margins on its rows. So does a flat untextured rectangle (a sprite, an axis-aligned quad, or a horizontal or vertical line) reaching both edges of the buffer's columns, such as a screen fade (`addCanvasMargins`, psx-spyro issue 0199); the margin continues from the rectangle's own edge. A producer quad placed between rows (an in-between letterbox edge) keeps its rows' fraction, so the margins end on the same scaled row as the centre.
- Copies, uploads and fills land in the image, and so in the buffer's columns 1:1.
- **Render-to-texture.** Textures, CLUTs and copy sources read the VRAM image, which stays exactly the
  device's. A draw into the display buffer that the guest later samples is read at its 4:3 extent,
  except through a read-back texture or a displayed-buffer read.
- **Displayed-buffer read.** A 15-bit textured sprite or polygon that maps a displayed buffer one texel per
  pixel, in a record that began with no capture held, reads that buffer's canvas at scale
  (`RecordRasterPlan::sampledCanvas`, `kOpCanvasTexels`): the buffer's columns from the VRAM image, the
  margins from the canvas's snapshot, the whole drawn window. A sprite reaching a buffer edge continues into
  that margin as a read-back one does. One canvas per record. User: C-12's visor, whose tint and afterglow
  are the previous frame read from the other buffer (psx-c12 issue 0013).
- **Read-back texture.** A guest that reads a displayed picture back (`StoreImage`), converts it on the
  CPU and loads it as a texture page leaves the margins out. Its title declares the page with
  `GpuDevice::declareReadBack` (`present::ReadBackTexture`: read rect, page, texture mode, index weights)
  while the read rect still holds what was read. `RecordRasterizer` captures those canvas pixels at
  scale, widened by M on a side that meets the buffer edge (`RecordCapture`). From then on, a
  textured sprite or polygon mapping the page one texel per pixel (an edge at texel 256 is written 255; rows past the
  draw area do not count) samples the capture through the
  weights (`RecordReadBack`, `record.frag` `readBackTexel`) and continues into a margin it reaches. A
  write into the page, a resync or a scale change ends it, a write later in the declaring record only until the next
  record; a title that converts, loads and draws the page in one frame declares it after the load. At 4:3 nothing is
  captured; an in-between samples but never captures. Users: Spyro 1's pause backdrop (psx-spyro issue 0212), Crash
  Team Racing's (psx-crash-team-racing issue 0051).
- **Recolour.** A guest that reads a displayed picture back, recolours it on the CPU and writes it back over
  itself gets native rows over the scaled image and never reaches the margins. Its title skips the read and
  the write and declares the map instead with `GpuDevice::recolour` (`present::Recolour`: rect, a 3x3 matrix
  of weights on the 5-bit channels and one shift, the mask bit kept). The planner draws it as a `Recolour` op
  over the rect in the image and, where the rect spans a margin canvas's buffer columns, over its margins on
  those rows, as a fill does (`emitSpanningMargins`); `record.frag` `recoloured` maps the target pixel in
  place, at every scale. The mirror counts the rect drawn. User: Spider-Man's level-exit tint
  (psx-spider-man issue 0035).

Internal-resolution pictures and margins exist only on the host, so the machine state's GPU section carries what
draws them again: native VRAM as the record image holds it after the last sealed record (1 MiB, read back through
`RenderState::resolve`; a save with no image to read faults by name), the tap's record in progress, each margin
canvas's buffer and windows
(`RecordRasterizer::canvasWindows`), and the presenter's newest two sealed records with their cut and screen
(`FramePresenter::save`). A load seeds `VramMirror` with the carried VRAM, none of it drawn, and the tap's resume
replays the carried record in progress's uploads, fills, copies and draw bounds into it. It drops every canvas; the
next show uploads the carried VRAM, makes the carried
canvases at the current reach and applies the carried records over it at scale (`RecordRasterizer::redrawRestored`),
then chains from the last of them. A double-buffered title shows the two buffers those records drew, so the first
presents after a load are the saving run's at full detail and full width (psx-mega-man-x4 issue 0044); an incomplete
carried record leaves the image resynced, at native detail until the next complete record. The load also relatches
the guest display plan (`RenderState::latchRestoredDisplay`), since the records sealed before the first present
after it stamp their windows from that plan. The carry adds about 1.3 MB to a Tomba! 2 state. The section also carries the CPU tick the
device's scanline clock had reached (`GpuDevice::clockTicks`), so the first access after a load runs the beam on from
there rather than from the access, as the SPU section carries `SpuDevice`'s run through its field.

The present shows the canvas at the display's per-column aspect, so 4:3 (M = 0) presents the VRAM
image itself. Known differences: a canvas reaching past column 1023 does not wrap, and a third
displayed buffer evicts one canvas, whose margins are black until redrawn.

### Crop

`widescreen = Crop` keeps the guest at 4:3 and shows the band of its picture the aspect keeps (`present::CropBand`), the
world at `q * m` and the title's UI at `p * m` over the whole display, centred (plan 0203). The image stays the device's
at S; each displayed buffer has a crop canvas (`gpu::cropCanvas`) that each primitive is planned onto first, at its
layer's scale, before the image. The title names UI packets through its `present::CropUiLayers`
(`GameRuntime::cropUiLayers`), asked at the seal and inside each replayed in-between; anything it does not name is
world. Crop is offered only to a title that provides one; otherwise the row is unavailable and the setting resolves to
Extend (`Mods::crops`). Check: guest RAM after a warp equals
the 4:3 run's, and `pshot` shows the HUD at its 4:3 size and place over the filled 16:9 world.

### The guest projection latch

A runtime may return a `GuestWidescreenProjection`. Declaring an aspect widens nothing: the title calls
`present::latchGuestProjection` at its measured guest projection publication site and applies the
returned plan to its own projection, culling and clipping. The latch takes three distinct title facts:
the GP1 display extent (decoded by the framework, including the 368-dot mode), the title-authored
projection extent, and the title-authored draw/clip width. `guest_projection_plan` widens each extent
from its own 4:3 width to the smallest even width that does not undershoot the aspect; on `record` the
guest keeps its retail centre and draw width and the canvas holds the margins. The plan is
frame-stable: presentation reads only the stored latch, and invalid or zero title geometry is refused.
`device` is always 4:3.

### What breaks a widening

The horizontal field of view is `OFX / H`, not `H`. Moving OFX outward at unchanged H is a widening;
a smaller H is a zoom. When a wide picture is wrong the projection registers are usually right and one
of these is not:

1. **A horizontal culling owner still comparing against a retail 4:3 literal.** The frustum widens,
   the cull does not, and the margins are empty (Mega Man X4 `is_on_screen` `0x8002B288`, Tekken 3's
   stage-tile wedge `FUN_8006D95C`). A title's native submitter culls through `psx::present::ScreenCull` over `recordCanvasColumns`.
2. **An authored 4:3 2D layout that never uses the margin.** A HUD moves only when a title producer
   anchors it.

`tools/port/widescreen_pair.py` names both verdicts: `WIDENED BUT OFF-CENTRE` and
`WIDENED BUT … MARGIN IS NOT COVERAGE`.

## Frame fence and pacing

`FrameLoopShell::prepareProduct(Game&)` validates the title's `Game::frameDriver`, installs the fatal
VSync trap as the last native binding at that address and requires the measured VSync fact. A
waiting `VSync(n)` (n = 0 or n > 1) returns one field's HBlanks (263 NTSC, 314 PAL) in `$v0`; `VSync(1)` does not wait
and returns the HBlanks since the last delivered field edge (`Timing::hSyncsSinceDisplayBoundary`, C-12 `0x800A1758`). `step` runs one
`stepFrame(Core&, frame)`; the driver calls `Game::presentation.commit(core, guestFields)` exactly once
per frame, `guestFields` being the measured guest display fields it covered (no default). The shell
aborts unless `FramePresenter::fence()` advanced by exactly one.

`GameRuntime::presentDeadline` decides who advances simulated display time and returns the present's host
deadline. The default, `FramePacer::subframeDeadline`, advances Timing, devices and the VBlank latch by the
represented field count. Every completed field raises VBlank; a VBlank the guest has not yet taken when the next field
completes is delivered first (`Hle::irqPoll`), because between turns the guest is waiting in VSync and takes each
field's interrupt, so an n-field step runs the guest VBlank handler n times. A title with its own field scheduler advances `Timing::advanceDisplayFields` per
delivered field and plans with `FramePacer::presentedFieldsDeadline`, which creates no field. An interval of n fields
ends n fields after the last delivered boundary, moved on by the whole fields the guest's work already ran past
(`EmulatedTime::advanceDisplayFields`), so every boundary lies on the field grid and the clock keeps the part field it
ran into; its parts are spaced back from that end, so the parts the guest already ran past arrive at once. A frame
driver's guest turn (`ExecutionBudget::untilFieldEdge`) runs to the next field edge, so a turn without a wait ends on
or just past that edge. In-betweens split the deadline of the same fields.

A frame driver that replaces a libetc `VSync(n)` counts `Timing::vsyncFields(n)`: VSync waits for field n-1 since its
last return, then for the next VBlank (Crash Bash `0x800320EC`), so guest work that ran past field k spans
max(n, k + 1) fields and the frame ends on the field grid. An owned loop takes n from the guest's cadence and still
counts this way: the extension is the guest clock, not a wait. Committing n alone leaves the SPU advances behind that
clock (psx-crash-bash issue 0045); the VBlanks follow the fields Timing delivers. Crash Bash's DisplayFrame override takes it. A driver whose
turn ends at the stock VSync (`StockVSync` notes the wait, `Timing::noteVSyncWait`) commits
`Timing::takeStepFields()`: the wait's fields less those earlier no-wait steps already delivered since its last return,
or, for a turn that ran out without a wait, the field edges it crossed (C-12, Vagrant Story). Toy Story 2's resident
loop commits its fixed count (psx-toy-story-2 issue 0059); Crash 1, 2 and 3 still run the guest's waits but deliver
each one's `vsyncFields(0)` fields and VBlanks at the wait (psx-crash issue 0031); the other titles whose loop is not
owned answer each guest VSync with one field (each title's frame-loop issue). Spyro 1, 2 and 3 need no count: the field owner's host
turn delivers each field as the guest clock crosses it and each `VSync(0)` takes the next, and the draws keep
their inline `while (VSync(-1) - last < 2)` loop, which gives max(2, k + flag) fields where `vsyncFields(2)`
would give max(2, k + 1) (psx-spyro issue 0217). Deadlines step at the guest's field rate (`field_rate.h`: NTSC 59.817 Hz, the console's 263 lines of 3413
video clocks), so an NTSC title on a 60.00 Hz display shows one present twice about every 5.5 s; that is accepted. A field that overruns its deadline by more than
an interval drops the debt in whole intervals (`pacePlan`), so later deadlines keep their place on the field grid.
NOPACE suppresses host waiting only. Each `Game` owns its `FramePacer`
and deadline; `paceSubframeFields`, `waitPresentedFields` and `hostScreenPace` plan and then sleep.

Each present, real or in-between, is built, then its show is scheduled for its deadline
(`DisplayPresenter::showAt`). The show happens at the first executor segment boundary past the deadline
(`GuestExecutor` calls `DisplayPresenter::showIfDue` after every segment), at the next ordering-table node or
GPU DMA block when a DMA2 transfer straddles it (`gpu::submitOrderingTable`, `gpu::dma2Block`: one Spyro DrawOTag
is 2-3 ms of host work inside a single segment), or, waiting for the deadline,
before the next build, show, repaint or pacer plan (`finishShow`), and `FramePresenter::commit` finishes it
before the next frame's composition starts. So the t = 1 present of frame N lands on time while frame N+1's
guest logic runs, and a frame's guest logic, the in-between's composition and build and the t = 1 build share
the whole logic-frame period: no half carries the logic alone (issue 0168). Showing before the wait offsets
the present by that work, and the two presents of a 30 Hz frame then alternate short and long intervals;
building after the wait makes a present late by its build (issue 0161). The line between the two is the swapchain:

- **Build** (`DisplayPresenter::build`, `buildInBetween`, `buildHostPicture` → `RenderState::buildDisplay`
  or `buildImage`): the overlay's CPU frame, the record raster (`presentRecord` →
  `RecordRasterizer::show`, whose plan grows with the internal scale), the device VRAM upload or the host
  picture upload, and the submit of that command buffer. A display present to the window builds no image: it keeps
  its plan and source (`RenderState::direct_`) for show, and draws only the bug report's 640x360 clip frame from
  the source (`present.frag`'s `PRESENT_BOX` variant, an average of up to 4x4 samples over the texels each clip pixel covers). A pane, a host
  picture, or a session presenting to a pane does the letterboxed pass into the present image here. The composed
  frame (`FramePresenter::composedRecord`) lives only through the build.
- **Show** (`DisplayPresenter::show` → `RenderState::show`): a command buffer that acquires the swapchain
  image without waiting (`acquireSink`), draws the screen into it (`recordScreen`: a display present in one pass
  from its source, as DuckStation does, else the present image letterboxed; the overlay over it), and submits,
  which presents; its fence is the present's end, and `dropsInBetween` reads the build's fence instead, because the show's also waits
  for the display (issue 0278). The present image is built from a pending
  one-pass picture only when something reads it (`buildDirectImage`): `lastPresented` (a pane host, a held
  title), `releaseRebuildable` and a state load before they free its source, and a window resized since the
  build, which then letterboxes it as before. `pshot` draws the same screen into an
  off-screen image at the sink size and reads that back. `GpuPerf::presented` is stamped here. The swapchain is MAILBOX, so
  neither the acquire nor the submit waits for a vblank; a build left in flight on the GPU only delays
  when the shown image is scanned out, not the call. The acquire never waits on the compositor either: our SDL
  fork's non-blocking acquire asks for the next image with a zero timeout and skips the sink when the compositor
  still holds every image (issue 0236). What bounds the GPU work in flight is `RenderState::submitPresent`: a
  build or show submit first waits, with the 5 s fault bound, for the present two presents back, the depth a
  swapchain gives a shown window; a hidden or minimised window has no other bound, and the kernel then blocks
  the submit itself until work queued seconds earlier retires.

A pane build with no host attached leaves nothing to show, and `show` does nothing.

**The window** (`RenderWindow`) is one path for players and tools. It is mapped unless
`PSXPORT_SHOW_WINDOW=0` asks for a hidden run (`agent_environment` does); a hidden run creates the same window unmapped, claims it with the same
present mode and runs the same build, pace and show, so a tool run stamps `GpuPerf::presented` and its
`[playcheck] presents:` line measures real pacing. On Wayland the tool window is a roleless surface: SDL
counts it as shown, the compositor never maps it, and its swapchain presents (MAILBOX) without waiting. Elsewhere
it is `SDL_WINDOW_HIDDEN`, for which SDL_GPU's acquire returns success with no texture before Vulkan is
asked (`VULKAN_INTERNAL_AcquireSwapchainTexture`, SDL 3.4), so every show is skipped and logged once
(`[sinkidle]`) and the run reports `intervals=0`. The audio device, the default pad recording and
which controllers open follow `RenderDevice::shown()`; presenting never does. A hidden run opens only the
control channel's virtual gamepad and reads the input it injects through the same drain; the hidden
window sets `SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS`, since SDL drops controller input while no window
has keyboard focus. `PSXPORT_PRESENT_SINK=WxH` creates the
window with exactly that drawable in pixels; otherwise it is `kWindowSize` in display units. Check: the log's `[render] window ... roleless, never mapped` line, and KWin's window list
(`qdbus --literal org.kde.KWin /WindowsRunner org.kde.krunner1.Match <title>`) never names it. Unpaced presents (the boot black, a movie's end, a boot card's last frame) build and show at
once. A movie frame is decoded and built before its field wait and shown after it (`Fmv::buildFrame`,
`showFrame`); Tomba's SCEA card builds its host picture, paces, then shows.

A pane present follows the same order through its host (`psx::present::PaneHost`, attached with
`TitleSession::setPaneHost` → `RenderState::setPaneHost`): every build (`buildDisplay`, a host picture's
`buildImage`) ends in `RenderState::finishBuild`, which counts the present and calls the host's `built`,
and `show` calls its `show` after the pane's wait. The picker attaches itself to
the focused panel, builds its own present image at `built` and shows it at `show`, so its cadence
is that panel's presents, in-betweens included. The selector is a host screen of the product: its Game
builds panes into its present image (`DisplayPresenter::buildPanes` → `RenderState::buildPanes`) and
shows it through `showPresentImage`, so the overlay, the RmlUi menu and host input are the ones a title
frame has. The picker's loop builds, paces with `FramePacer::hostScreenPace` and shows itself only on an
iteration where the focused panel did not present, and skips the pace when the panel's step already paced its fields (`title-host.md`). A pane
samples the session's newest present image (`RenderState::lastPresented`; `title-host.md` for when a
panel counts as ready).

A pane's present image is filled, not letterboxed: `present::fitPicture` (`viewport_layout.h`) centre-crops the
source to the image's shape at its displayed 4:3 aspect, a guest picture at the rendered resolution
(`PresentInputs::fill`) and a host picture (a native movie) through its sampled uv rectangle; the picture then
covers the whole image. The crop's first column joins the display origin in the row's own unit (`planPresent`): a
halfword per column at 1555, three bytes per column at 24bpp, where `disp.x` is a byte. The
selector draws each picture 1:1 at its own size, centred on its panel's cover rectangle and cut by the
seams (`PickerPanes`), so nothing is cropped to fit or magnified. A panel's `PSXPORT_PRESENT_SHOT_AT` captures its
pane image, which the selector draws only once the panel is ready (a boot prefix shows the logo over black);
`pshot` captures the window the player sees.

The vertical fit is the television's scanout window, not the guest's GP1(07) range: Beetle `gpu.c` scans NTSC from
line 16 for 240 lines and PAL from line 20 for 288, doubled at 480i (`GpuDevice::displayArea` sets
`DisplayArea::windowLines/windowTop`). `planPresent` fits `ScanoutWindow::lines` and places the GP1(07) rows at
their offset inside it; `present.frag` draws the window's unscanned rows black. With GP1(03) off
(`PresentInputs::blanked`) no row is scanned out and the present is black, as the console's screen is (psx-c12
issue 0012). Checked 2026-12-15 on Tomba! 2 and Spyro 1-3 (`gp1` channel logs each change): none turns the display off after
its boot, through logos, movies, the title, demos, warps and fades, so none of their screens goes black on it. A title that alternates 240- and
239-line ranges between its two buffers (Mega Man X4's title) keeps one scale. A title
that leaves lines of the window black, where a television's edge hid them, declares the others with `GameRuntime::visibleLines()`: they span
the height of the screen, a column keeps its shape (`ScanoutWindow::screenLines`), and `guestWideExtentWidth` widens by as many columns as the
sides then need. Two rows a line at 480i (Tomba! 1's 640x480 SCEA card). Declared: Tomba! 1 and 2, Vagrant Story, Tekken 3 and Spyro 1 224 lines,
Crash 1/2/3, CTR and Spyro 2/3 216, Crash Bash 232. A GP1(07) range of exactly the declared count is the picture itself, wherever it
starts (Tomba! 2 moves its 224 lines from line 0 to line 8 at its first area; the `gp1` channel logs it). Check: consecutive presents of a static
double-buffered screen differ only in the unscanned row.

### Auto, a pane, and the internal-resolution budget

Auto is `round(sinkHeight / 240)`, or over the title's `visibleLines` — one render sample per PSX scanline — bounded by `videoStatus`'s
budget, which is derived from the whole 1024x512 VRAM at scale and costs real memory because
`RecordRasterizer::ensureImage` holds that image in four textures. The budget is 640 MiB at 14 bytes
per scaled VRAM pixel, which admits 9; `kIresCeiling` caps it at 8.

A pane measures its own present image, not the window. Each panel is given its settled cover rectangle
(`PickerLayout::imageSize`), so the selected panel renders at the display's resolution for its share of
the window; a paused panel keeps the size it last presented at.

The play check's missed-vsync count (`GpuPerf::presented`, the RunEndReport `presents:` line) judges
each present against its own paced deadline. Every pacing call reports the fields it holds the next
present for (`GpuPerf::heldFor`, quota / parts); a movie frame reports the whole fields its predecessor
was shown for (`MovieFieldGrid::show`, below). Reports before one present add up, and a present nothing paced is held for
one field. An interval is a miss when it is over held fields + 0.5 display refresh periods, so a
2-field frame at 33 ms is on time and at 50 ms is late. `longest_miss_run` counts consecutive misses.
The wall-clock `presents:` line is the one real-time check; it needs a quiet host.

### Cost and cadence

`GpuPerf` (`debug/gpu_perf.*`, a stale name: it meters CPU, GPU and pacing) reports what a frame and a present cost
in units no host load moves, so two builds are compared on any host, paced or unpaced. Counting runs while the `perf`
channel is on (`PSXPORT_DEBUG=perf`, REPL `debug perf`); off, each hook is a cached branch.

- **CPU, per logic frame.** `lucent::perf::WorkClock` (Lucent `work_clock.h`) counts user-space instructions retired by
  the product's threads: the emulation thread and the `Coro` fibers it resumes (Tomba's guest tasks), which never run
  at once. Each thread reads only its own counter (`lucent::perf::ThreadWorkCounter`:
  `perf_event_open(PERF_COUNT_HW_INSTRUCTIONS)`, user space only, one event per PMU on a hybrid CPU); a `Coro`
  handoff banks the leaving thread's work. Where no
  counter opens (`perf_event_paranoid` above 2, a VM without a PMU, macOS, Windows) the unit is thread CPU time, and
  every line says so (`cpu-ms`, "NOT instructions"). One read per boundary. The frame driver's `frameBegin`,
  `markPre`, `phaseBegin`/`phaseEnd` and `frameEnd` split the frame into `pre`, `padfence`, `audio`, `game-logic`,
  `present`, `replay` (`ReplayFrame::beforeDraw`, the in-between runs of the draw section) and `other` (the rest
  after `markPre`); phases nest and an inner phase's work is not its parent's.
- **GPU, per record present.** `RecordRasterizer` counts what each `show` records (`render/gpu_work.h`): draws,
  pipeline binds, render passes, texture copies, triangles, pixels its draws cover at the internal resolution (the
  raster plan's quads, once per draw), copy pixels and bytes uploaded. These follow from the record, ires and the
  canvas. The sink pass into the present image (fixed by the sink) is not counted.
- **GPU time, per pass.** With `gputime` on as well as `perf`, `GpuTimer` (`render/gpu_timer.*`) stamps each command
  buffer when acquired and again at each label's end (`RenderDevice::stage`, `submit`), through our SDL fork's
  timestamp pools (`SDL_PROP_GPU_DEVICE_TIMESTAMPS_BOOLEAN`, Vulkan with `VK_EXT_host_query_reset`). A present's
  stamps are read a few presents later without waiting, so pacing and CPU lines stay the player's. On a device
  without timestamps every submit waits for its fence instead and the wait is charged to its label, which serializes
  the CPU and the GPU; the report's first line says which.
- **RenderDoc captures.** An unmapped window never presents a swapchain frame, so RenderDoc's own frame boundaries
  never come. On Linux, `PSXPORT_RENDERDOC_AT=<present indices>` under `renderdoccmd capture -w -c <file> <binary>`
  captures each listed present from its record rasterization to its present-build submit through RenderDoc's in-app
  API (`debug::RenderDocCapture`). RenderDoc 1.45 hooks X11 windows only, so a Wayland session also sets
  `SDL_VIDEO_DRIVER=offscreen`. `tools/renderdoc_times.py` lists a capture's draws by GPU time, headless; its times
  rank draws roughly and overstate small ones (see the script).
- **Cadence, from the plan.** Every scheduled present (`DisplayPresenter::showAt`) is due the fields its pacer held
  it for (`GpuPerf::heldFor`) after the one before, a field lasting the guest's field period. The guest moment it
  shows is `from + t (shown - from)` in records (logic ticks). A simulated 60.00 Hz display shows at each vblank the
  newest present due by it; `cadence:` counts the logic ticks each vblank advances. A 30 Hz title at fps60 reads
  almost all `0.50`, with a `0.00` about every 5.5 s from the 59.817 Hz field on 60.00 Hz; `unknown` counts vblanks
  across a present that names no record: a movie, a load, and every present with fps60 off (`FramePresenter::commitSealed` names no shown record there). The pacer's real
  deadlines do not enter it, so it reads the same unpaced and on a loaded host.

Lines. At run end, always: `[playcheck] cadence: vblanks=… planned_presents=… unknown=… logic ticks advanced per
60.00 Hz vblank: 0.50x… 0.00x…`. With `perf` on: `[perf] cpu run-end: <frames> logic frames metered in <unit>`, one
`[perf] cpu <phase>: p50 p99 max Minsn/frame, total Minsn` line per phase and one for the whole `frame`, then
`[perf] ops run-end` and, per named operation a `GpuPerf::operations()` scope meters at its owner's entry (Lucent
`OperationMeter`: `overlay-update`, the menu's per-present `RmlOverlay::newFrame`, and `overlay-draw`, its
`recordGpu` into the sink pass), `[perf] op <name> self|inclusive: insn/call`, `per frame: insn/frame` and
`calls: calls/frame` lines, then
`[perf] gpu run-end: <n> record presents metered` and one `[perf] gpu <count>: p50 p99 max <unit>/present, total`
line per count; with `gputime`, `[perf] gpu time: p50 p99 max ms/present` and one `[perf] gpu time <label>:
ms/present` line per submit label (`record`, `record composed`, `present build`, `show`, …). Percentiles are at most
1.6% high (`lucent::perf::CountHistogram`); max and total are exact. With
`perfframe` on, one `frame N insn: pre=… total=…` line per logic frame and one `present gpu: …` line per present,
raw counts, for diffing two runs frame by frame; with `gputime`, also a `present gpu-ms:` line per present.

Comparing two builds follows the `perf-units` skill: the same deterministic recipe (a warp and held buttons,
`PSXPORT_NOPACE=1`, the judgement ires and sink) on each with `perf` on, at least two runs a side, and
`perf_compare.py` over the logs. Measured on Spyro 1: on one build the GPU counts repeat exactly and the CPU phase
totals within about 0.1%, whatever the host load. The meter's own cost (the boundary reads and the covered-pixel sums)
is about 0.2% of the process's user-space instructions at 8x. A `preseq` dump converts the picture on the CPU inside
the present phase, so meter runs take none. The planner's work per primitive is the same at every S.

## Movies

`Fmv` (`runtime/psx/movie/native_fmv.*`) plays an STR stream on the stream's own clock
(`movie_clock.*`). At `begin` it reads the leading sectors: the sector period is one XA sector's
audio (`xaSectorFormat`) over the XA stride, 150 sectors/s for a silent movie, and the frame slot is
the sector distance between two frame ends that no XA sector separates, kept only when every such end
in the leading sectors sits on that one whole-sector grid. Frame n is due when its slot has been read,
so frames are evenly spaced whether or not an XA sector falls in their slot; a stream with no slot is
due at each frame's last chunk, when a libpress player's `StGetNext` hands the frame over. Tekken 3's
title movie is such a stream: 15 sectors per 2 frames (20 fps at 150 sectors/s), its frame ends 6, 7
or 8 sectors apart; the first pair of ends whose distance divided evenly had been taken as an 8-sector
slot, which ran its picture about 7% slow against its audio. `MovieFieldGrid` shows each frame
from the first display field at or after its due time and reports the whole fields its predecessor
was held for, at most one picture per field.

Audio is the clock the sector period is derived from. The first XA sector is queued when the drive
delivers it, which starts the audio device; later XA sectors are read on their own cursor and queued
one second ahead, so a host stall shorter than that does not starve the device (an underrun would leave
the audio permanently behind the video). The movie ends when its
audio has played, or, after `endAtFrame(n)`, when frame n has been read (a player that stops at its
own frame count, with its audio). The `fmv` debug line per frame and the `done` line report the audio lag (wall time
minus the device's played position on the movie clock, device latency included); it stays flat when
nothing drifts.

While `Fmv::presenting()`, the movie's frame is the field's only present: a title's frame driver
rotates its fence unpresented and delivers to the guest field clock the fields the step covered
(`FramePresenter::commitUnpresented(core, fields)`), so the guest's fields follow the movie's. A driver
that delivers right after the step reads `Fmv::stepFields()` (the shown frame's hold, or the wait to the end;
Tekken 3 `CoreMachine::commitMovieFields`); one that delivers a turn's fields at the top of the next turn takes
`Fmv::takeStepFields()` there, which also counts the opening turn (0 fields) and the turn after the end
(Tomba! 2 `FrameDriver::runPass` and `BootCards`, Toy Story 2 `CoreFrameBoundary::displayFieldQuota`). The
`begin` and `done` lines name the guest field the movie began on and the one its fields end on.

`DisplayPresenter::build` ends each frame's picture: the build, then its dumps. `show` reports the watchdog's
main-present completion once the picture is in the window; a `Transition` present (a movie end, a boot
card) reports watchdog progress only.

## Interpolation availability

`GameRuntime::interpolates()` is the title's answer to whether it ships 60 fps interpolation. `Mods`
reads it before loading settings: a title that does not interpolate refuses a saved or environment
`fps60`, omits `fps60=` on save and has no fps60 row.

## Owner journal

`OwnerJournal` (`game.ownerJournal`) turns each interval's findings and refusals into rows, one per reason,
section entry and screen: `ReplayRefused` and `IntervalHeld` with its cause (`Cut`, `StaleShown`, `NoPrevious`,
`ChainBreak`, `NotReplayed`). A refusal row names the refused section's entry as the function, its image and
generation, and a sample address; every row carries intervals seen and lost, the screen's title-owned key and warp
route (`TitleDebugMenu::screen`) and the `decomp_pipeline.py` command for the entry. The screen of an interval is the key `TitleDebugMenu::screenKey` read when S was
sealed, so rows land on the screen S shows. The decomp command (`OwnerJournal::decompCommand`) names the
image through `TitleDebugMenu::decompImage`: the booted executable by default, each overlay's manifest entry
and extracted file where a title declares them (Tomba 2, Toy Story 2); `--target` decompiles the function and
`--function-at` asks the block PC only when it differs. A route may be several control lines separated by
`; `, each run once the screen the one before reaches is shown. Rows the presenter makes for itself
(`StaleShown`, `NoPrevious`, `ChainBreak`, `Cut`) carry no code; they are pacing and history, not RE tasks.
A new row logs one `owners` line; the `owners [n]` control verb lists them, most intervals lost
first; each screen change and run end writes the rows as JSONL under `PSXPORT_OWNERS_DIR`, which a bug
report attaches.

## Bug report capture

A bug report takes three pictures of one frame. `psx.png` is the guest draw area from the device VRAM,
captured by `BugReportSession::frameSealed` right after `FramePresenter::commit` seals the next record, so
every title produces it through the one commit path. `screen.png` is that sealed frame's first whole present
(`BugReportSession::presented`, from `DisplayPresenter::showScheduled`: the present that shows that sequence
and is not an in-between). With no sealed frame shown whole within 4 fields the newest present is the
screenshot and the report says the device render was not captured. `motion.png` is an APNG of the last second of window
presents: `PresentClip` keeps 60 layers of a 640x360 RGBA8 GPU texture array (about 55 MB of VRAM,
allocated on the first window present), letterboxes one GPU blit per swapchain present into the next
layer and records its time, and downloads the ring only when a report is written. Nothing in it is
CPU work per present, and its size does not depend on the internal resolution. The saved setting
`PSXPORT_BUG_REPORT_CLIP=0` turns it off on hardware that cannot spare the memory: no texture, no blit, and
reports carry no `motion.png`.

`draws.jsonl` is the sealed frame's record, one line per entry in draw order (`DrawListReport`): each primitive's
command, vertices with their places, texture page, CLUT, blend, OT slot, draw site, packet and the guest writer
of its first word (`OwnerLedger`), and `screen`, its box as fractions of `screen.png` in the units of
`report.json`'s marks. The box comes from `RenderState::placement()`, where the screenshot's present put guest VRAM
(`present::placePlan` over the plan and the record picture's VRAM origin); a crop band and a host picture have
none, and their entries carry no box.

A report reproduces from `state.bin`, the whole machine state (`psx::state::saveToFile`) taken at the
reported frame, loaded with `PSXPORT_LOAD_STATE` on a writable copy of `memcard.mcr` (the state restores
the card it held). `repro.pad` from boot is kept, but a replay follows only the build and settings that
recorded it: Spyro 1's 2026-10-31 reports replay deterministically on a later build and still walk
elsewhere after the first gameplay phase (psx-spyro issue 0225). A title whose frame driver keeps native
state names it through `GameRuntime::nativeState`, and a state carries the active code images
(`images` section), so a fresh process loading it can dispatch the title's loaded overlays.

The title selector runs no guest, so its report carries `screen.png` (the newest present after 4 fields),
`motion.png`, the present frame and the build, and none of the guest captures (`BugReportSession::attachGuest`).

## Status

The native and GTE draw paths, the render queue, painter, keyed blend and every title's
`RenderCapabilities` are deleted, and so are the state producers and the frame composer: an in-between is a
replay of the title's draw section or S as drawn. `record` and `device` are the only paths. Remaining work:
depth for every title but Spyro 1, and depth for guest-code SWC2 stores.
