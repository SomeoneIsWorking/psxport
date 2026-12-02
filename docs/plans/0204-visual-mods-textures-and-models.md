# 0204 — Visual mods: replacement textures and models, with HTTP-driven editors

User, 2026-11-13: "we can maybe mod some visuals in other games too, I was thinking maybe we can remodel
Tomba 2 Tomba for example to be higher quality but we need tools for that, we might need an agentic tool
for 3D model editing and texture editing" … "By 'agentic' I mean a tool you can interact with by like
HTTP" … "We can make our own tools like texture editor and model editor with HTTP hooks".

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
- Existing online packs (user, 2026-11-13: "most of them are upscales so maybe not"): none found for
  Spyro 1 or Tomba 2 (searched 2026-11-13); the Emulation General list has no Tomba entry, and most PS1
  packs target Beetle PSX HW. Whether to load third-party packs at all is open; the loader's keying
  decides which existing packs could load.

## Phases

1. Survey Tomba 2's model and texture formats and where a replacement would hook in.
2. Texture pack loader (keying, invalidation on VRAM writes) in psxport.
3. Model replacement in the record path.
4. The editors and their HTTP surfaces.

## Progress

User, 2026-12-01 (Fedora): "I want to start Tomba! 2 model and texture editor work I mentioned some time ago,
along with sea&sky mod". Started 2026-12-01 with phase 1 on Tomba 2.

Phase 1, Tomba 2 (2026-12-02), tomba2-decomp 4adcdea `tomba-model.md`: Tomba is 17 rigid parts (render records with a
parent index and a composed world rotation and position), each with a geometry block of GT3/GT4 records in
part-local s16 coordinates, 298 triangles in all, every one sampling one 4-bit page at VRAM (448, 256) through ten
CLUTs at x 496. Rebuilt from a RAM dump with each part's rotation and position, the mesh is Tomba standing. Textures
reach VRAM as LZ-packed LoadImage rectangles per texture group (`texture-groups.md`).
