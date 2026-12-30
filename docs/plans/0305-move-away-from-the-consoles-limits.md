---
id: 0305
title: The ports move away from the console's limits
status: in-progress
created: 2026-12-25
---

# 0305: The ports move away from the console's limits

The user wants the ports to depend on the console less and less. What a title keeps in console-sized pools runs out once the picture is
wider and the view longer; it then loses objects or ends the program (psx-tomba 0188).

## Phases

1. **Packets.** `HostPackets::takeOver` moves a pass's packets out of guest memory between two objects, at their place in the draw
   order, so no view can fill a title's packet pool. `HostPackets::makeRoom` is the one line a title calls between two drawers: once
   fewer bytes than it asks for are free, the packets move and the pool's cursor starts again. The survey is below.
2. **Native emitters write to the host.** A drawer the port already owns builds its packets in host memory and never in the guest's pool.
   This also saves the copy through guest memory that every in-between makes (0219).
3. **Object, record and queue pools.** Where a title drops an object because a guest table is full (cull queues, render records),
   the port owns the table without the limit, as Tomba! 2's ground lists already are (psx-tomba 0175).

4. **What the ports add is drawn as a PC game draws it** (user, 2026-12-30: forget the PS1 and its limits, these are PC games). Added
   grass, shadows and effects use a real depth buffer, instancing and the full view distance, never the console's drawing order or
   budgets. Where a scene has no depth to test against, the scene gets it. First: Spyro's grass (psx-spyro 0285).
   Done for the grass on 2026-12-30: one instanced lawn in true depth (`docs/presentation.md`, Ground cover). Left: actors still
   paint over terrain in slot order and are tested by depth only against the lawn, which costs a draw more for each run of an
   actor's parts (60 to 96 a present in Spyro 1). True depth against terrain too would save it, once an actor's sort bias is
   known not to hide a sunk foot.

A state the game's own logic reads stays in guest memory, so saves and quick saves keep working.

## Survey of the packet pools (2026-12-25, by reading the code; sizes per draw buffer)

Worst risk first. "Drops" means the game's own check leaves polygons out; "none seen" means no check was found in the drawers read.

| Title | Pool | When full | What fills it more | State, and where the call belongs |
|---|---|---|---|---|
| Tomba! 2 | 0x14000 | ended the program | 16:9, longer view | On the host: `PacketPool::makeRoom` (psx-tomba 0188) |
| Toy Story 2 | 0x83D4 at buffer+0x1924 (the polygon slots follow at +0x9CF8), cursor 0x800A1608 | none seen: the packets run into the polygon slots | 16:9, longer view | On the host: `PacketRoom` before the objects and each actor (psx-toy-story-2 `game/render/packet_room.*`). With the threshold forced to the whole pool, levels 12 to 14 draw the same pixels |
| Crash 1 | 0x16000 (0x1E000 and 0x1CC00 in two levels) | no check; two early levels use more than 0xD000 | objects in the 16:9 margins | `makeRoom` before each object, `titles/crash1/frame/object_walk.cpp` |
| Crash 2, Crash 3 | 0x16400 (more in some levels) | none seen; the object queue drops objects at 0x1770 / 0x1A40 bytes | wider object culls | `HudQueue::makeRoom` before the objects; the queue is phase 3 |
| C-12 | cursor 0x1F80006C, end 0x1F800070 | drops the farthest terrain | the Far and Farthest settings | Done in the title (psx-c12 0028): the native terrain pass keeps what finds no room on the host and hands it to `HostPackets::insertAfter` when the long table is spliced. `takeOver` did not have to learn the title window |
| Tomba! 1 | 0xC000 at 0x800B3188, cursor 0x1F800164 | no end check | 16:9 | On the host: `PacketPool::makeRoom` (psx-tomba titles/tomba1 0026) |
| Crash Team Racing | 0x17C00 to 0x25800 by mode and track, `PrimMem` at back buffer +0x74 | drops | 16:9, more players | Not needed so far: about half was free on three tracks with one player and on Crash Cove with two and four. `makeRoom` would also take the nodes `ViewMargins` matches its wide run against |
| Vagrant Story | 0x20000, `vs_main_prims` | none seen | 16:9 | On the host: `battle_packets::makeRoom` before the model pass and each model (psx-vagrant-story 0078). At most 0xB4A8 used in 20 rooms at 16:9 |
| Spider-Man 1/2 | 0x17000, cursor 0x800B54B0 / 0x800C248C | drops faces | 16:9, longer view | Not needed so far: 0x6600 used on the first roof. A trial of `makeRoom` before each face list lost most of the world: the packets hang on table slots that the final walk no longer enters. Find what takes empty slots out of the table first |
| Spyro 1/2/3 | by title | the far terrain pass stops, the near ones have no check | 16:9, longer view | Terrain and sky go to the idle buffer's pool (`RoomiestPool`, psx-spyro 0284): at least 0x6A14 bytes left in every level at 16:9. `makeRoom` does not fit: the depth bins become one chain only when the draw ends |
| Crash Bash | 0x1800 by default, levels pass their own | none seen | hardly anything: meshes have their own buffers, the pool holds sprites | None needed so far |
| Mega Man X4 | 999 sprites of 0x28 bytes, own arenas for modes and bars | drops | hardly anything | None needed |
| Tekken 3 | 0x2A80 or 0x3038, cursor 0x800ADF64 | none seen | nothing: it holds the on-screen display | None needed |
