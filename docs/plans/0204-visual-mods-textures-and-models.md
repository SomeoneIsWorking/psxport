---
id: 0204
title: Visual mods: replacement textures and models, with HTTP-driven editors
status: in-progress
created: 2026-11-13
updated: 2026-12-08
---

# 0204 — Visual mods: replacement textures and models, with HTTP-driven editors

User, 2026-11-13: mod visuals in the games, for example a higher-quality Tomba model in Tomba 2, which needs
tools: our own model and texture editors that an agent drives over HTTP.

## Shape

- Player-supplied packs loaded at run time and never distributed: replacement textures keyed by the
  guest's VRAM upload, and replacement models drawn in place of a recognised guest model (first case: a
  higher-quality Tomba in Tomba 2).
- Our own texture editor and model editor, each serving an HTTP control surface through
  `lucent::http::Server`, so an agent can inspect and edit beside a person.

## Prior art (2026-11-13)

- DuckStation's texture replacement (experimental) and Beetle PSX HW's use different, incompatible
  keying; most community packs target Beetle PSX HW
  ([DuckStation wiki](https://github.com/stenzek/duckstation/wiki/Texture-Replacement)).
- Blender has HTTP-controlled addons for agents (mcp-for-blender, formerly blender-mcp;
  jlpschell/blender-mcp-server; dcc-mcp-blender): evidence for the command surface, licences unchecked.
- Daemeous's rood-boi fork (CC0) loads HD texture packs for Vagrant Story: its loader may be copied.
- VS Reimagined's 4K texture pack forbids use with other ports or emulators without written permission
  from HDRcade.
- Existing online packs (user, 2026-11-13: most are upscales, so probably not): none found for
  Spyro 1 or Tomba 2 (searched 2026-11-13); the Emulation General list has no Tomba entry, and most PS1
  packs target Beetle PSX HW. Whether to load third-party packs at all is open; the loader's keying
  decides which existing packs could load.

## Phases

1. Survey Tomba 2's model and texture formats and where a replacement would hook in.
2. Texture pack loader (keying, invalidation on VRAM writes) in psxport.
3. Model replacement in the record path.
4. The editors and their HTTP surfaces.

## Progress

User, 2026-12-01 (Fedora): start the Tomba! 2 model and texture editor work, along with the sea and sky
mod. Started 2026-12-01 with phase 1 on Tomba 2.

Phase 1, Tomba 2 (2026-12-02), tomba2-decomp 4adcdea `tomba-model.md`: Tomba is 17 rigid parts (render records with a
parent index and a composed world rotation and position), each with a geometry block of GT3/GT4 records in
part-local s16 coordinates, 298 triangles in all, every one sampling one 4-bit page at VRAM (448, 256) through ten
CLUTs at x 496. Rebuilt from a RAM dump with each part's rotation and position, the mesh is Tomba standing. Textures
reach VRAM as LZ-packed LoadImage rectangles per texture group (`texture-groups.md`).


Step 1 built (2026-12-02): `TextureReplacements` (`runtime/psx/present/texture_replacements.*`) tracks each sealed
record's uploads by content hash with the parts written over since (Tomba 2 keeps CLUT rows in its model page's unused
corner, so a write ending the whole upload lost the page); the planner stamps `kOpReplace`, `record.frag` samples
`u_replace` (binding 6; the storage buffers moved to 7-9, the in-pass attachment to 10). Verbs: `tex list`,
`tex export <hash> <4|8|15> <path> [clutX clutY]`, `tex import <hash> <4|8|15> <scale> <path> [clutX clutY]`. Shown
in the fishermen's town: Tomba's page `35572DEB52A877CB` (448,256 64x256) exported through CLUT (496,488), imported at
4x tinted with a grid; his skin parts drew the art with the grid inside each native texel, his hair kept its own CLUT.
Step 2 built (2026-12-02): `indexed` art (`tex export|import ... indexed`) holds palette indices in its red channel and
draws through the primitive's live CLUT (`kOpReplaceIndexed` in word 14); index 0 stays transparent. The live upload
table is machine state: the `textures` section of a state file carries each upload's rect, hash and written parts.
Shown on Tomba's page: indexed 4x grid art drew on every part through its own CLUT, and kept drawing after
`state save`, 90 frames, `state load`.
Art made at run time (2026-12-08, for psx-tomba plan 0077, better fire): art may cover part of its upload (`Art::x`,
`y` and its size: the design's sub-rect), so a sheet in a shared page costs only its own texels; may hold `phases`
images side by side in the atlas, image i drawn by a record whose moment (`FrameRecord::moment`: 1 when sealed, the
in-between's t when `ReplayFrame` assembles it) is in (i / phases, (i + 1) / phases], so art can change across the
logic frame with no upload per present; and may be `semiTransparent` (`kOpReplaceSemiTransparent`), its covered
texels' STP set whatever the guest texel under them, so smoothed art can spread past a cut-out edge. `remove` drops art
when its owner's setting goes off. A primitive may carry its own moment (`DrawPrimitive::artMoment`), picked in place of the record's: a title
names it by packet address as its draw runs (`GameRuntime::artMoments`), the sealed record and each replayed
in-between copy it to their primitives, so an animation that holds a frame across logic frames, each node on its own
count, shows its own progress (psx-tomba's A06 flames hold each frame two ticks).

User, 2026-12-08: asked for a better Tomba model. The plan's goal case: a higher-quality Tomba in Tomba 2, behind a default-off
setting, made without a hand artist.

Steps 3-6 built (2026-12-08): `VisualPack` (`runtime/psx/mods/`) loads `<user data>/mods/*/pack.json` (art and
per-slot glTF meshes keyed by the slot's source hash) while the Mods tab's Visual Packs row (`visual_packs`, default
off) is on; the gpu perf line counts `replaced triangles`. `ModelSlots` names a title's slots for `model list`,
`model export <slot> <glb>` and `model import <slot> <glb>`. psx-tomba's `PlayerModel` draws Tomba's 17 parts from the
pack through each area's own list emitter (design above), and `tools/better_tomba_pack.py` makes the first pack: PN
level 3 meshes (298 triangles to 2682) and his page at 4x indexed. Shown on the Ally (2026-12-08, ires 0, fps60, sink
3840x2160, unpaced, fishermen's town, a recorded walk-and-jump replay): off byte-identical to main a24a5bc1 / psx-tomba
963e7d9c over 15 presents, main and the change each run twice, and Spyro 1's boot to its first level the same over 6
presents; on, two runs identical; his hair and limbs rounder and his art smooth, every part's rim the retail one so no
joint opens, and in-betweens halfway between their reals as with the setting off. Crops in psx-tomba
`scratch/model/`: `stand_pair.png`, `run_pairs.png`, `jump_pairs.png` (off left, on right), `inbetween.png` (real,
in-between, real; off above, on below). Cost on: CPU frame p50 43.5 to 75.5 Minsn per logic frame, replay 14.7 to
28.6, GPU triangles 2.24 to 3.07 k per present, pixels unchanged. Open: that CPU cost, each pack triangle running the
emitter's GTE record body over host memory one record at a time (batching a part's records in one body run is the
next step); the corner colours keep retail's nibbles.

## Design (2026-12-02, with Fable)

- **Texture key.** The hash of a GP0(A0) upload's pixels (`Gp0RecordTap`'s `VramUpload`); a pack entry names
  `{upload hash, sub-rect in words, bpp}`. Not texpage/CLUT/uv at draw time: that names a place, not content.
- **Palettes.** `rgba` entries are keyed also by the hash of the CLUT entries the primitive sampled; `indexed` entries
  are a k-times index image looked up through the live CLUT, so palette cycles and their in-between cross-fades keep
  working.
- **Sampling.** `TextureReplacements` (`runtime/psx/gpu/texture_replacements.*`) holds live VRAM rect -> atlas slot.
  The tap stamps a primitive whose texel box lies wholly in one live rect; the planner makes it a replace op and
  `record.frag` samples the atlas, like the outline atlas. Coverage from the PNG's alpha, STP from the guest texel.
  The stamp rides in the record, so in-betweens and redraws carry it. A write over a live rect drops only the primitives that sample it; a state
  file carries the live upload table. Colour stays 15-bit (the record image's 1555).
- **Models.** Pack-built record lists fed to the title's own model emitter in place of a part's guest list, so the
  replay moves them and the OT orders them; replaced parts drawn with model depth order. Slots are named by the title
  (`ModelSlots` subclass, e.g. `tomba/part03`), meshes are glTF per part in part-local units.
- **Pack.** `<user data>/<slug>/mods/<pack>/pack.json`, `textures/<hash>[-<clut hash>].png`, `models/<slot>.glb`;
  owner `VisualPack` (`runtime/psx/mods/`), enabled in the Mods tab. Existing DuckStation/Beetle packs are not loaded.
- **Editors.** Verb groups on the debug channel (`tex list/at/export/import/set/fill/undo/save`, `model
  list/export/import/subdivide/move/view/save`) inside the running port, later an RmlUi panel over the same verbs.

## Better Tomba design (2026-12-08, with Fable)

- **Seam.** `Render::cmdListDispatch` arms the part it is about to draw when the title's `ModelSlots` names it and the
  pack holds a mesh for its geometry block's content hash (a suit that swaps blocks draws retail). The area's own native
  list emitter (unlit, lit and overlay families) asks the arm at its list entry: a replaced part's GT3 list runs the
  pack's records one by one through the family's own record body over one `HostMemory`, so per-area depth modes, cue,
  near clamps, scroll and culling stay the emitter's; its GT4 list draws nothing; both return the guest's end of list.
  Guest RAM, the guest pool and the guest OT stay as the guest left them. The model's packets are linked as host
  packets into the bucket each one's body picked, in retail link order across the whole model (later records first in
  a bucket), when the model's draw ends. An area whose emitter is still guest code draws him retail.
- **Records.** Each replacement triangle is a GT3 record copying its source record's code, flags, CLUT and tpage words
  (the glTF `_RECORD` attribute names it), with its own corners, byte UVs and corner colours. The UV fraction a
  subdivided corner needs rides beside its projected place (`GtePlace::u`/`v`, host packets only) and the rasterizer
  adds it to the byte UV; with no fraction the setup is the console's.
- **Depth.** Every sub-triangle takes the bucket its emitter computes from its own corners; no per-pixel depth inside
  the model (eyes and mouth are layered decals that rely on slot order).
- **Mesh.** PN triangles, level 3 (9 sub-triangles a triangle), GT4s split on the rasterizer's diagonal. Normals from
  positions welded per part, used only for the curved patch; UVs and colours barycentric per base face, so every texel
  box stays inside its retail face. An edge whose faces meet past a dihedral threshold, an open edge and a T-junction
  edge keep straight edge control points; boundary edges stay straight, so each part's rim is retail's and no joint
  opens (step 8 is not needed). The thresholds are art parameters, not RE.
- **Shading.** None added: his records are unlit, so there is no game light to shade from; baked corner colours are
  interpolated as retail's Gouraud is.
- **Art.** His page at 4x, indexed: the model's faces rasterised into the page give each texel its UV island and CLUT;
  the page through its CLUTs is upscaled smoothly and each art pixel takes the index, among the source texels around
  it in its own island, whose colour under that island's CLUT is nearest; index 0 stays transparent and no index is
  invented, so every CLUT and palette effect keeps working.
- **Tool.** `psx-tomba/tools/better_tomba_pack.py` talks to a running port's debug channel while Tomba is drawn,
  exports his parts and page (`model export`, `tex export ... indexed`, `vramraw`), builds the meshes and art and writes
  the pack into the player's user data; nothing game-derived is committed.

Steps: (1) `TextureReplacements` with `tex list/export/import`, rgba, one Tomba texture cell at 4x; (2) indexed
entries, CLUT keys, invalidation and state-load rehash; (3) `VisualPack` on disk, Mods rows, lean shader variant, perf
count; (4) `model list/export` through `ModelSlots`; (5) the emitter's host-list seam, `model import`; (6) model depth
order, whole-Tomba replacement; (7) panels and edit verbs; (8) seam skinning if needed.
