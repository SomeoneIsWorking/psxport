---
id: 0204
title: Visual mods: replacement textures and models, with HTTP-driven editors
status: in-progress
created: 2026-11-13
updated: 2026-12-05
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

Steps: (1) `TextureReplacements` with `tex list/export/import`, rgba, one Tomba texture cell at 4x; (2) indexed
entries, CLUT keys, invalidation and state-load rehash; (3) `VisualPack` on disk, Mods rows, lean shader variant, perf
count; (4) `model list/export` through `ModelSlots`; (5) the emitter's host-list seam, `model import`; (6) model depth
order, whole-Tomba replacement; (7) panels and edit verbs; (8) seam skinning if needed.
