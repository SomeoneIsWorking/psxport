---
id: 0276
title: The recompiler left blocks to the interpreter when a branch inside them landed on a delay slot
status: resolved
symptom: a race in Crash Team Racing costs far more CPU than other titles; the run-end recompiler line counts millions of interpreted blocks as target_is_delay_slot, load_delay_at_target and target_beyond_block
state_items: S013
tags: recompiler,performance,ctr
created: 2026-12-24
updated: 2026-12-24
---

# 0276 — A branch onto a delay slot sent the whole block to the interpreter

Found from a player's report of frame rate dips in CTR on a Steam Deck (psx-crash-team-racing 0055).

**Cause.** The scan refused a block when a branch inside it landed on a delay slot, landed past the end of the words
it read, or met a load still in flight that the target instruction uses. CTR's hand-written drawing code does all
three all the time: 10.9 million interpreted runs over a short route, 82% of them for the delay slot.

**Fix.** Such a landing gets a pad: its own copy of the instruction, run as an ordinary one with the load it arrives
with, which then goes on to the next instruction (or to another pad). Where the flow runs past the block's last word,
the scan reads on. `block_scan` resolves the landings, so both backends share the decision. The three refusals are
gone.

**Shown.** CTR's `arcade-crash-cove-drive.pad` over 6,900 fields: the interpreter's and the recompiler's traces agree
at all 485,187 checkpoints (497 million block entries, RAM hashed at every 64th checkpoint). On the Ally, unpaced at 1280x800 with
interpolation, a race went from 57 to 67 logic frames a second at the start and 76 to 85 later on; interpreted runs
fell to 0.15 million, all of them a load in flight at a block's entry.

The store path a translated block calls is one inlined function now, and the undo log copies a byte, a halfword or a
word without a call: the same replay costs 857 billion instructions instead of 889 billion.

**Not shown.** The ARM64 backend carries the same change and compiles, but has not been run through the comparison.
