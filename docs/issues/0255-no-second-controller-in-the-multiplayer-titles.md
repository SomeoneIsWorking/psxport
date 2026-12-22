---
id: 0255
title: Tekken 3, Crash Bash and CTR read one controller only
status: open
symptom: A second controller drives player 1, so versus and split-screen play cannot be started by two people
state_items: []
tags: [input]
created: 2026-12-22
updated: 2026-12-22
---

# Tekken 3, Crash Bash and CTR read one controller only

Found by reading, not by playing (2026-12-22, while listing features for RecompLauncher). `GameRuntime::padPorts()` is
1 unless a title overrides it, and with 1 every connected controller adds into port 1 (`HostInput::poll`). Only
Tomba! 2 and Mega Man X4 override it, for co-op. Tekken 3 needs 2 ports; CTR and Crash Bash also offer 3 and 4
players through a multitap, which `kPadPorts` (2) does not cover. Tekken 3 and Crash Bash are nearly pointless
without it, and online play (plan 0239) stands on it.
