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

User, 2026-12-08, after seeing `stand_pair.png`: no visible difference in the model; make the body
parts, hands, feet, hair and head more detailed. Subdivision adds no detail: the next pack builds new geometry per
part (hands with fingers and thumb, feet with toes and heel, tapered layered hair spikes, a rounded head with ears,
nose, brow, eyes and mouth, rounded limbs with elbow, knee and shoulder, a torso and the shorts' cloth edge), each
inside its part's frame and pivot, textured from his own art in his CLUTs.

User, 2026-12-08, with three reference images of official Tomba art (an FMV still, a waving render and a full-body
render; copyrighted, kept out of every repo and pack), noting the first is an FMV still: he needs ears, hair and
hands. The next pass rebuilds those three to
match: thick, chunky hair locks sweeping back and up, layered, with a tall crest and long locks down the back; large
round ears standing out sideways with an inner bowl; hands with four fingers, knuckles, an opposed thumb and a palm,
curled into a real fist; the painted eyes and mouth unchanged.

Method (2026-12-08): Blender is the modelling tool. The model editor as built is the `model export`/`model import` verbs
(steps 4-5; its panels and edit verbs are step 7). `psx-tomba/tools/better_tomba_pack.py export` reads each part from
the running port; `build` runs the committed `psx-tomba/tools/better_tomba_detail.py` in Blender headless (`blender -b
--python`), which builds each detailed part in its own frame and pivot (parts recognised by render command,
tomba2-decomp `tomba-model.md`), takes each new triangle's UVs and source record (CLUT) from the retail face it
projects onto and bakes its corner colours, and writes the part glTF the pack loads. His page is upscaled by Real-ESRGAN (ncnn,
Vulkan) and turned back into palette indices in his CLUTs.

Host pass (2026-12-08): a replaced part is drawn as one host pass instead of its records run through the emitter's guest
record body: `PlayerModel` projects the part's distinct mesh points once (`Gte::projectCorner`, an RTPT corner's SXY, SZ
and FLAG) and walks each triangle through the area emitter's own record steps as a `HostRecord`, which answers them from
values (NCLIP, AVSZ3 and DPCS through the GTE engine, the source record's x-hide and GT4 rules) and keeps full 8-bit
corner colours. Off is byte-identical to main f5a18e34 / psx-tomba 70edd282 (fishermen's town, 8 presents, two runs of
each, ires 0, fps60, sink 3840x2160, unpaced, on the Ally), and Spyro 1's boot to its first level the same over 6
presents. With the subdivided pack, replay went from +95% to +8% of off and the main frame from +74% to +17%; what is
left is the framework's per-triangle record path (`RecordPlanner::Builder::addTriangle`, plane setup and welds), the
same per triangle as the game's own.

Detailed pack (2026-12-08, second pass): torso, head, pelvis, upper arms and legs keep their retail faces, each cut in
four with its edges bowed along PN normal curves, so the painted face, shorts and toes stay on the face they were drawn
for and nothing stretches; the shin carries a knee ball about its pivot, so the knee stays closed mid-stride; the feet
get five toes out of their front edge; the head gets ears raised over the painted ones and a small nose; the hands are
a palm, four fingers curled into a fist and a thumb, held to the retail hand's extent on each axis. Forearms and the hair
tail stay retail (the game draws the wristband around the forearm, so any growth there swallows it). New shapes take
their texels by projection back onto the retail face they land on, flat palette colour where no face fits; the 4x art
picks each pixel's index among those its texel and neighbours use, so the upscale brings in no new colour. The first
detailed pass (lofted limbs, a fitted skull with two-layer hair spikes, brows, chin) read worse than retail in several
frames (face and chest overlapping, smeared textures) and was replaced. 242 triangles in the replaced parts to 1,448.
Crops in psx-tomba `scratch/model/` (main checkout; off left, on right): `q_body.png`, `q_head.png`, `q_feet.png` (the
walk-and-jump replay, presents 420 to 560) and `q_face.png` (a walk toward the camera, presents 115 to 145). Cost on
(same replay): CPU frame p50 41.4 to 45.1 Minsn per logic frame, replay 14.2 to 14.5, render thread 18.4 to 22.5, GPU
triangles 2.21 to 2.62 k per present.

Third pass (2026-12-08, after the user's reference images): the hair is 16 locks over the rounded head, its spikes
drawn in to a round cap: three off the forehead, a crest, two over the temples, four over the crown, one at the back,
two flaring behind the ears and three hanging down the back. Each lock is a tube three quarters as thick as it is wide
along a spine that sweeps back and curls at its tip, full most of its length and closing round, in his hair CLUT's mid
entry; its corner colours brighten from root to tip with light and dark strands round it. The hair tail cards are
locks the same way. The ears are turned cups over the painted ones, skin outside and a darker bowl in, from his lower
face's palette. The hands are a palm, four fingers with knuckles and a thumb, curled into a fist or, on the game's
open-hand block, spread flat. The second pass was wrong that the open hand is a separate draw: it is a block swap.
While it is open, parts 4 and 7 switch to an 11-triangle card with painted fingers (`1E5D2DC0DC44C3EC`,
`7D1277EAE107016A`, the walk-and-jump replay's frames 476 to 698), and at frame 550 the head switches to a mouth-open
block (`B9B109A60ACA8026`). `export` run at those moments merges them in; the earlier search sampled one moment. The
set is 2,432 triangles (2,480 with the mouth-open head). Crops in psx-tomba `scratch/model/` (main checkout, off left
and on right): `p3_c_head.png`, `p3_c_body.png`, `p3_c_feet.png` (walk-and-jump, presents 420 to 560), `p3_w_head.png`,
`p3_w_body.png` (walk toward the camera, 100 to 250) and `p3_views.png` (front, side and back at 2x beside the FMV
still, which stays out of every repo and pack). Cost on, same replay: CPU frame p50 43.5 to 50.9 Minsn per logic frame,
replay 14.7 to 16.0, render thread 18.6 to 26.5, GPU triangles 2.24 to 3.10 k per present.

Fourth pass (2026-12-08, after review: the ears read as flat tan discs, the hair as flat pink plastic, and the render
thread rose 8 M over the second pass). Each ear sits on the painted one, found from its brown texels on that side of
the head, and is as large as their spread, so the painted ear no longer shows beside it. It is shaped as a wide root
sunk into the head, an outer wall, a rolled rim that drops toward the face so it reads as a C, and a deep bowl, all in
entries of his skin palette. Corner colours now carry ambient occlusion baked by Cycles over the whole part (64
samples, reaching 0.35 of the part's extent from its centre), scaled on the points the bake sees as open, so the gaps between locks, the lock
roots and the ear bowls fall into deep shadow. The locks take three of his hair entries in turn, darker than before so
the bands and highlights do not clip, with stronger strand bands. The front locks and the crown flare out to the
sides into a round mop, and the crest lies back. Triangles: three rings per lock instead of four, four-sided fingers
and a six-sided palm, so the set is 2,070 triangles (2,118 with the mouth-open head). Crops `p4_*.png` beside the
third pass's. Cost on, same replay: CPU frame p50 43.5 to 49.8 Minsn per logic frame, replay 14.7 to 15.7, render
thread 18.9 to 25.4, GPU triangles 2.24 to 2.98 k per present. The render thread is still 3 M over the second pass.

User, 2026-12-08, after the fourth pass's sheets, asked whether Tomba's hair should be spiky. Yes: in all three references
every lock is thick at its root and tapers to a sharp point, as the game's own hair does, and the fourth pass's blunt
curled tips read as a mop. Fifth pass: each lock is a spike, as wide as the lock's LOCKS width at its root and
narrowing evenly to a sharp tip one more stretch of its spine beyond the spine's end, curving back and up; the crest
stands as a tall spike. The occlusion bake, darker roots and strand bands stay. The locks take his hair CLUT's warmer
entries (6 to 8, the least blue of the ramp) instead of 7 to 9, and the silhouette keeps about the fourth pass's size.
Triangles and cost are unchanged from the fourth pass (2,070 in the set; render thread p50 25.4 Minsn on). Crops
`p5_*.png`, `p5_views.png` beside `1.png`.

User, 2026-12-08, after the fifth pass: too much was wrong with the model; go back to the
game's model and only add small details. Sixth pass, from the game's model: every part keeps its own triangles,
silhouette, proportions, art and corner colours, and the pass 3 to 5 hair locks, ear cups and rebuilt hands are gone.
What stays on top: each hair spike's tip drawn out 6% along itself so it ends sharper, the shins rounded and the knee
balls, his page at 4x. Tried and left out, each looking worse somewhere: rounding the hair (a crack along the crest
where it turns edge-on), rounding the torso, arms, pelvis and thighs (their pieces sort apart in the ordering table and
open cracks), knuckle bumps (the fist reads as torn), rounding the open hand (thins its thumb to a sliver), and toes
(lumps and frayed tips off the feet). Finger separations are not added: the game paints his fingers on the hand's few
faces and the 4x art carries them. The crack check (every present of both replays, off against on, thin lines the
new model leaves that off does not) finds none; its top scores are the 4x art's own differences. The set is 286
triangles (head 72, mouth-open head 84, shins 65 each); cost on against off (walk-and-jump replay): CPU frame p50
43.5 Minsn both, replay 14.5 against 14.7, render thread 19.4 against 18.6, GPU triangles p50 2.27 against 2.24 k
per present. Crops and views `p6_*.png`, each retail | new.

## Better Tomba design (2026-12-08, with Fable)

- **Seam.** `Render::cmdListDispatch` arms the part it is about to draw when the title's `ModelSlots` names it and the
  pack holds a mesh for its geometry block's content hash (a suit that swaps blocks draws retail). The area's own native
  list emitter (unlit, lit and overlay families) asks the arm at its list entry: a replaced part's GT3 list projects
  the mesh's points once and walks each triangle through the family's own record steps as a host record (host pass
  above), so per-area depth modes, cue, near clamps, scroll and culling stay the emitter's; its GT4 list draws nothing;
  both return the guest's end of list.
  Guest RAM, the guest pool and the guest OT stay as the guest left them. The model's packets are linked as host
  packets into the bucket each one's body picked, in retail link order across the whole model (later records first in
  a bucket), when the model's draw ends. An area whose emitter is still guest code draws him retail.
- **Records.** Each replacement triangle is a GT3 record copying its source record's code, flags, CLUT and tpage words
  (the glTF `_RECORD` attribute names it), with its own corners, byte UVs and corner colours. The UV fraction a
  subdivided corner needs rides beside its projected place (`GtePlace::u`/`v`, host packets only) and the rasterizer
  adds it to the byte UV; with no fraction the setup is the console's.
- **Depth.** Every sub-triangle takes the bucket its emitter computes from its own corners; no per-pixel depth inside
  the model (eyes and mouth are layered decals that rely on slot order).
- **Mesh.** Each part's retail faces rounded, plus new pieces where they read (detailed pack above): hair locks, ears
  and hands after the user's references (third pass), built in Blender. A knee closes with a ball about the shin's pivot. Sizes and counts are art parameters, not RE.
- **Shading.** His records are unlit, so there is no game light to shade from: the pack bakes corner colours (key
  light and occlusion in the part's frame) and the emitter's cue applies over them as over retail's.
- **Art.** His page at 4x, indexed: the model's faces rasterised into the page give each texel its UV island and CLUT;
  the page through its CLUTs is upscaled by Real-ESRGAN and each art pixel takes the index of its island's CLUT whose
  colour is nearest among those its texel and neighbours use; index 0 stays transparent where the texel under it is, so every CLUT and palette effect keeps
  working.
- **Tool.** `psx-tomba/tools/better_tomba_pack.py`: `export` talks to a running port's debug channel while Tomba is
  drawn (`model export`, `tex export ... indexed`, `vramraw`) into the player's user data; `build` runs the Blender
  script and the upscaler and writes the pack beside it; nothing game-derived is committed.

Steps: (1) `TextureReplacements` with `tex list/export/import`, rgba, one Tomba texture cell at 4x; (2) indexed
entries, CLUT keys, invalidation and state-load rehash; (3) `VisualPack` on disk, Mods rows, lean shader variant, perf
count; (4) `model list/export` through `ModelSlots`; (5) the emitter's host-list seam, `model import`; (6) model depth
order, whole-Tomba replacement; (7) panels and edit verbs; (8) seam skinning if needed.
