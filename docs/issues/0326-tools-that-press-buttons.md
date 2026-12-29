---
id: 0326
title: Some tools press the game's buttons
status: wontfix
symptom: trailer and test tools steer a title with simulated presses
state_items: []
tags: [tools]
created: 2026-12-30
updated: 2026-12-30
---

# 0326: Tools that press buttons

Not a defect. The user's rule is about simulated input that can reach other programs: a virtual pad on the system, uinput, events sent
to the desktop. Input that stays inside the product is allowed, the control channel's button commands and the replays of
bug reports among it (user, 2026-12-30).

The rule was first read as "no simulated press at all", so 0f2ea823 and one commit in each title removed the control channel's
`press`, `release`, `hold`, `tap`, `key`, `text`, `mouse`, `gamepad` and `touch` verbs, `tools/psx_pad.py`, `tools/port/game_music.py`,
the comparison drivers `tools/oracle/{compare,compare_cores,picture}.py` and the titles' tools that pressed. All of it is back.

These verbs push SDL events into the product's own queue and attach SDL's in-process virtual gamepad; nothing leaves the process.
`menu choose <row>`, added meanwhile, stays: it does what choosing a menu row does, without a key.
