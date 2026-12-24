---
id: 0286
title: A disc the port cannot play ended in a message no player could use
status: resolved
symptom: started by a launcher with a disc image, the port shows an error box and closes; it says "is not a disc this program can play"
state_items: []
tags: [setup, disc, windows]
created: 2026-12-24
updated: 2026-12-24
---

# 0286: A refused disc ended in a message no player could use

RecompLauncher report 229319 (2026-12-24, Windows, Crash collection v0.3.5): the game "keeps crashing" on every start.

It is not a crash. The disc image handed over is Crash Bandicoot: Warped with as many sectors as the original US disc and the same
program header, but its program differs from the original: a changed copy. The port refuses it rightly, since its own code replaces
functions of the original program at fixed addresses. `ProductHost::runDisc` ended with code 2, and the
failure box (0260) showed the log's line: one sentence for each game of the collection, and "this one needs the disc whose SCUS_942.44
has SHA-256 ...". Nothing in it said what to do. The setup screen, which can take another disc, was only used when no disc was
named at all. Every title shares this path.

**Fix.** The refusal opens the setup screen: "This disc cannot be played", the reason in words for the player (a changed copy or
another version of the game, another game's disc, or a file that cannot be read), which disc is needed, and the button to choose
another. A hidden run still ends with code 2.

Seen on the Ally with C-12 in a shown window of a hidden compositor: a changed copy and a file that is no disc image each left the
setup screen open with its reason and "C-12: Final Resistance, US version (SCUS_946.66)". Not tried: another game's disc (the test
account cannot read one), and the same on Windows.

Seen on Windows (Wine, 2026-12-24) with Crash v0.3.7's package and a changed copy of Warped: the program stays open on that screen, says it is a
changed copy or another version, and names the disc it needs.
