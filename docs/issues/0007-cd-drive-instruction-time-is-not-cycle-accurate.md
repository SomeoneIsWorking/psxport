---
id: 7
title: CD drive instruction-time is deterministic but not cycle-accurate
status: open
symptom: emulated CPU time charges one tick per guest instruction, about half an R3000's cycles; CD deadlines and VBlank placement inside long draw-less work are ordered but not cycle-accurate
tags: cdrom,timing,r3000,accuracy
created: 2026-08-21
updated: 2026-12-05
---

## Resolved: yielded-field starvation

The CDC tick callback read `Timing::guestInstructionTicks`, while a title such as Mega Man X4
executes a small amount of guest code and yields at every VSync. A 2x sector deadline is 225,792
nominal CPU ticks, so counting only the instructions between yields delayed a sector for roughly 250
display fields. Host sleeps and a title-specific faster drive would only mask that ownership defect.

`EmulatedTime` is now the one per-Game CPU-time owner. Executed guest instructions advance it,
and the shared display-field boundary advances it to the next boundary derived from the guest's GP1
NTSC/PAL standard, even when `PSXPORT_NOPACE` disables host sleeping. Q32 accumulation retains the
fractional NTSC duration; instruction work already spent inside a field is not added twice, and a
late CPU resynchronizes the following boundary without catch-up debt.

The hermetic `test_cdc_emulated_time` forces the shipping CDC deadline through instruction-heavy and
yield-heavy paths, distinguishes deadline-minus-one from due, checks two half-fields against one
whole field, and rejects invalid cadence. On the real `SLUS_005.61` disc, the former loader boundary
at `0x80012E38` returned at field 67, reached `0x8001512C`, and continued through the Capcom-logo task
`0x8001DAF8` at field 83. The old clock hit the retail 601-poll timeout after LBA224 and rearmed the
request; the shared clock serviced LBA225 and continued through LBA269.

## Remaining proven limitation

Executed code currently advances emulated time by one tick for an ordinary guest
instruction and two ticks for a control instruction plus its delay slot. This makes sector ordering
deterministic and gives instruction and yielded-field execution one shared time domain, but
it does not model R3000
opcode latency, cache effects, memory wait states, GTE occupancy/stalls, or DMA/bus contention.

The 451,584 and 225,792 deadline thresholds come from 33,868,800 divided by the nominal 75/150
sectors per second. Applying those physical-cycle thresholds to one-tick-per-instruction time is an
ordering approximation. Cross-game runs prove that it removes the synchronous FIFO race; they do
not prove exact wall-clock-equivalent drive rate.

## Guest-visible effect beyond the CD (2026-10-28)

The same gap moves guest-visible VBlank placement inside long draw-less work. Spyro 1's level start
(psx-spyro issue 0215): from `LoadLevelScene`'s `g_LevelTicks` zero (`0x80013698`) to the first game-tick
store (`0x80033A6C`) the console executes 364,988 instructions in about 724K cycles (Beetle PC observer
timestamps; the observer's ordinal counts executed opcodes on the interpreter, `pc_observer.c`), about 2 per
instruction, and crosses one VBlank. The product runs that whole step in 387,818
instructions from a field boundary, short of one 566,206-tick field, so `g_LevelTicks` stays one behind for
the rest of the level. That span is the first calibration case if the cost model is built (see Deferred).

## Deferred (2026-10-28)

No player-visible defect traces to this gap. The only effect found is Spyro 1's `g_LevelTicks` one
tick behind the console after a level load (psx-spyro issue 0215), which shifts level-tick-driven
animation by one game frame. That it cannot be seen in play is reasoned, not shown: no run compared it.
CD reads are instant by design, so drive-rate accuracy is not a product goal.

The units question is answered for now by instructions: the in-segment device clock
(`runtime/cpu/segment_clock.h`) commits Lightrec's executed-instruction counter, one tick per
instruction. It does not read Lightrec's cycle counter, which runs about 1% ahead of
`kLightrecCyclesPerInstruction` × instructions in real code; committing from it made a segment's
charge depend on where overrides split the code (psx-crash issue 0039). The factor only converts
budgets to Lightrec's cycle target while this is deferred.

Reopen when a player-visible defect traces to the clock. The fix then is a cost model in the one
`EmulatedTime` owner (opcode, memory wait-state and GTE stall costs), checked against the console
oracle's cycle timestamps across code paths with different instruction and stall mixes, starting
from the Spyro 1 level-start span above. Until then, diagnostics and claims say "emulated CPU ticks"
or "nominal threshold", never "cycle-accurate" or "physical 75/150 Hz".

## Session transcripts (2026-12-05)
Transcripts (2026-10-28 workflow agents) only record the deferral above and psx-spyro 0215 deferred with it; no later fix or user report.
