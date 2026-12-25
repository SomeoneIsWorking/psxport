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
   order, so no view can fill a title's packet pool. Tomba! 2 uses it. Next: a survey of each title's packet pool at its fullest
   view, and the same call where a pool can fill.
2. **Native emitters write to the host.** A drawer the port already owns builds its packets in host memory and never in the guest's pool.
   This also saves the copy through guest memory that every in-between makes (0219).
3. **Object, record and queue pools.** Where a title drops an object because a guest table is full (cull queues, render records),
   the port owns the table without the limit, as Tomba! 2's ground lists already are (psx-tomba 0175).

A state the game's own logic reads stays in guest memory, so saves and quick saves keep working.
