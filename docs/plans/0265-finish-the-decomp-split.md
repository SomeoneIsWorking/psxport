---
id: 0265
title: Finish the decomp split, and take guest addresses from the decomps at build time
status: in-progress
created: 2026-12-23
updated: 2026-12-23
---
# Finish the decomp split

Asked for 2026-12-23, ahead of new port features on the titles named here; bug fixes players need still come first. The
rules are the `decomp-split` skill's; the overview over all projects is `DECOMP-SPLIT.md` in the user records.

| Step | What | State |
|---|---|---|
| 1 | Mega Man X4: `SomeoneIsWorking/mmx4`, our fork of `sozud/mmx4` (AGPL-3.0, as the port itself; nothing of it enters psxport), holds the notes and the port's names | done 2026-12-23 |
| 2 | Crash Bash: `SomeoneIsWorking/crash_bash_decomp`, our fork of `jake-r-r-w/crash_bash_decomp` (MIT), holds the notes and the port's names | done 2026-12-23 |
| 3 | Tomba: the overlay names of `docs/guest-addresses.md` are in the decomps' maps; 25 wait for their overlay in the decomp's `docs/unplaced-overlay-names.md`. The list stays as the index of native owners | done 2026-12-23 |
| 4 | Addresses generated from the pinned decomps at build time, title by title | C-12 (`psx-c12`, `game/facts/title_facts.h`) and Crash 1/2/3 (`psx-crash` plan 0001) done 2026-12-23; then the title whose release comes next |

## How a title takes its addresses

`SomeoneIsWorking/symbol-constants` (owner: the lf2 agent) is pinned by each title as `external/symbol-constants`. No title and no
psxport tool carries a generator of its own; a title plan that names a psxport generator means this one.

1. The decomp gets `config/images.toml` (each image, its map, its sections; the scratchpad as `[[memory]]`) and
   `config/layouts/<image>.txt` for the structures the port reads. An overlay is an image of its own.
2. The title calls `symbol_constants(<target> IMAGES … NAMESPACE <title>::symbols)`; a port constant becomes a use of the
   generated name.
3. The proof is a compile-time comparison of every old constant with the new one, and a build.
4. The build tools fetch the generator and the decomps where a clone lacks them (`psxport_fetch.init_title_maps`), so a title
   declares only submodules its build may fetch.
