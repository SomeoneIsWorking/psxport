---
id: 0350
title: A bug report held no performance figures
symptom: a player reports that the picture rate drops, and the report only says so through the delays of its one-second clip
status: resolved
created: 2027-01-01
updated: 2027-01-01
---

# 0350: A bug report held no performance figures

The user on 2027-01-01, having assumed that reports carry performance statistics: "That's just unacceptable". Their report of the drops in
Tomba! 2's mine (psx-tomba 0200, 0201) had only the clip's picture times, one second of them, and agents searched for the place by running the game.

Every report, the player's own and one asked for from outside, now carries `performance.jsonl`, a summary in its facts, the machine and
`settings.ini` (`docs/presentation.md`, Bug report capture). A title gives the player's place with `GpuPerf::playerAt`; Tomba! 2 does.

Checked in one hidden, paced run of Tomba! 2 in the mine: a stall put in on purpose (a screenshot) is one picture of 172.6 ms in both kinds of report, at
its place, `late_ms` 156; the form's report was filed through injected input, and its zip holds the file. Not in it: the GPU's own time a picture.
Not run: a report from the title selector, and a shown window.

The run log is the other place with these figures, and `remote_install.py` emptied this machine's: it asks the title's launcher for its launch plan, and the
launcher clears the log it is given. It now gives the launcher a log of its own.
