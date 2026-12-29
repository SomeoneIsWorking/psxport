# Test-only oracle architecture

The oracle exists to diagnose the first divergence; it is not a gameplay engine. The production
library executes non-native guest code on its own interpreter (`runtime/cpu/guest_executor.*`). Any
reference emulator is built into separate test/diagnostic targets that the gameplay library and
consumers do not link and cannot select through configuration, CLI, or UI.

User, 2026-07-01: a real oracle is needed for interleaved divergence comparison.

That requirement remains: comparison must align meaningful game state, report the first observable
divergence, and state each instrument's blind spot. No product configuration selects an oracle.

## Separate targets

- The gameplay `psxport` library contains the guest executor, canonical `Core` state, memory/device
  owners and native dispatch; the independent oracle remains a separate target.
- A test-only interpreter target may reuse the production state types and memory/service interfaces.
  Its CPU state and diagnostic provenance are per test core.
- The Beetle GPU is not an oracle: it is the product's GPU device (`runtime/psx/gpu/gpu_device.*`), the
  only VRAM and register file the guest observes. `RenderPath::Device` presents its display area.
- A test harness links the production library and the test-only oracle libraries, drives both
  with authenticated user data, and compares explicitly declared state at named barriers.

Building the harness is what selects the oracle. No runtime engine selector enters the product config
or UI. Product-link inspection names the objects/symbols examined and proves the absence of a second
engine or engine selector.

## State-aligned comparison

Native services may complete console waits synchronously, so equal presentation-frame numbers need
not represent equal game progress. Comparisons use ordered, title-owned state predicates:

1. Run each core toward the next checkpoint using per-core input policy.
2. Park the first arrival without advancing its guest state.
3. Once both arrive, compare only the declared CPU/game/device state and name every excluded field.
4. Report both cores' frames, cycles, executed instructions, checkpoint reachability,
   and first differing byte/register.
5. Resume toward the next checkpoint.

The framework owns the barrier mechanism. The consuming title owns checkpoint predicates, legitimate
exclusions, and representative input. An absolute frame count is not a state predicate.

## Shared comparison driver

`tools/oracle/compare.py` implements the procedure above once for every consumer, over
`tools/oracle/compare_cores.py`'s two core sessions: the product under `PSXPORT_REPL=1` and the
full-console host (`CONSOLE.md`). A title supplies a module satisfying `compare.Title`: its declared
main-RAM ranges (decisive or informational), named exclusions with reasons, ordered checkpoints with
a reach policy each, a game-frame barrier (`advance`: the console is VBlank-stepped, and a product
whose REPL step is one field is too, so the title steps such a core until its guest main loop has
run exactly one frame, usually with `step_until_counter_resets` on the guest's per-field counter),
the per-core pad latency between a park point and the frame whose input read sees a hold
(`lookahead`) and a held-input gameplay schedule. The title's thin `tools/oracle_compare.py` builds a
`compare.Product` from its own launch owner and calls `compare.run`.

The driver delivers the same pad to the same game frame's input read on both cores (`Driver`,
`Playback`), drives the console first at each checkpoint so the product's settle frame reads the
console's arrival pad, and treats the title's pad words as decisive so a delivery difference fails
before anything downstream, unless the title's park point already holds the next frame's input (its oracle notes say
so). Tomba! 2 (`psx-tomba/tools/oracle_title.py`) and Spyro 1
(`psx-spyro/tools/oracle_spyro1.py`) are the consumers.

## Audio comparison

Every checkpoint and gameplay segment also compares the SPU. Both cores run Beetle's `spu.c`, so its
`SPU_StateAction` section is the one description of SPU state: the product writes it through the REPL
`spu <path>` verb (`runtime/psx/debug/debug_commands.cpp`), the console cuts it out of
`retro_serialize`, and `tools/oracle/spu_state.py` decodes both by entry name. Per voice it compares
keyed (ADSR phase not release), sounding (envelope nonzero), pitch, start address, ADSR, volume
controls and the reverb/FM/noise bits (for a voice silent on both cores only keyed and sounding are decisive: the
rest is what its last note left, and a note played during a load the product removed leaves other values); per
SPU the control register (less its transfer-mode bits), main,
reverb, CD and external volumes, the reverb base and the 0x1C0 configuration block (decisive only while either
core's reverb output volume is nonzero: the console's BIOS shell leaves its own configuration behind, which a
title that never turns reverb on keeps silently). Envelope level,
decode address, loop address and sweep progress are informational: removed loads mean the two SPU clocks
never line up sample for sample. Whether each core's last field put out any sound at all is decisive: on
the console that is its whole libretro output, on the product the SPU mix with the title's own music
(`TitleAudio::mixFrame`) mixed in, so both sides are what the player hears. The report names the first
divergent voice or register and lists both cores' sounding voices.

Blind spot: the CD audio samples the SPU mixes in are not compared, only the CD volume and enable bits.
A register difference at one checkpoint can be phase: Tomba! 2's `field` checkpoint reports SPUCNT CD enable
`0xC081` against `0xC080` and CD volume `0x0000` against `0x6388`, both written by the guest's own CD-mix
sequence (`C0A0`/`C0A1` toggles and per-frame CD volume fades), which the product reaches 288 game frames
sooner; the registers agree again at `gameplay[0]`.

Validated 2026-10-27 (`scratch/player-bugs-2/spu-validate/validate.py`, `validate.log`) on a product dump and a
console dump from the same Tomba! 2 checkpoint: each against itself matches with no difference rows; a
seeded voice 5 pitch, SPUCNT or voice 7 envelope byte reports exactly that field first (the envelope as
`sounding`, with the level row informational); a silent output against an audible one reports
`output audible`. First cross-core match 2026-10-28: Tomba! 2 `gameplay[0]` (RAM and SPU, sounding voices
19-23 on both; `psx-tomba/scratch/player-bugs-3/oracle-b.log`).

What a removed load does to the audio: Tomba! 2's fisherman dialog song keeps playing through the console's
30-frame area load and keys three more notes; the product's load takes one frame, so its song stops three notes
sooner. The voices those notes used then differ (`free_roam`), and so does which voices libsnd steals for the
next song (`gameplay[1]`). The same holds at `game_stage`: the menu confirm sound plays its full 17 frames on both
cores, but the console spends them inside the load, so it is silent at arrival and the product is not.

## Evidence rules

- Validate the comparator with a matching case and a deliberately seeded register/RAM divergence.
- Validate reachability before interpreting the absence of a difference.
- Keep hardware, CPU, state, and pixel questions separate; no single oracle answers all of them.
- A boot, logo, FMV, or non-interactive scripted pose is limited checkpoint evidence, not gameplay
  conformance.
- Preserve exact source/target identity, settings, state fields, exclusions, and denominators in the
  report that uses the result.

## Available evidence and blind spots

| Instrument | What it can answer | Blind spot |
| --- | --- | --- |
| Independent Beetle/Mednafen CPU trace tools under `tools/oracle/` | Instruction/call boundaries and selected CPU/device state against an independent implementation | Not automatically aligned to a native title checkpoint; scope must be declared |
| `tools/oracle/gte_compare` | psxport's GTE engine against Beetle's `gte.c`, op by op, on logged or randomized register files | Beetle flags a 44-bit MAC sum of exactly 2^43-1 as overflow and psx-spx does not; reported as a separate boundary count, not a mismatch |
| Test-only flat MIPS interpreter | Guest CPU/RAM behavior on reached paths using psxport state/memory seams | Shares psxport platform models and is not an independent device oracle |
| `RenderPath::Device` picture | The guest's own GP0 stream as drawn by the GPU device | Does not prove producer renders or record rasterizer correctness; shows only what the guest programmed (a title that bypasses PutDispEnv leaves the device's display mode at reset) |
| Guest dispatch tables and no-op arms | Whether original title data selects/submits a behavior or draw | Says nothing about final appearance |
| SPU state section at a checkpoint | Each voice's key state, pitch, ADSR and volumes, and the SPU registers, against Beetle on the console | CD audio input samples; sample-exact envelope timing |
| Record renderer readback | What the record rasterizer presented | Cannot establish what original hardware should produce by itself |

## Retained observations

The existing in-process interpreter/software-GPU work established useful, bounded facts that remain
valid inputs to later tests:

- State barriers are required because synchronous native CD/service ownership makes native and
  console-style paths reach the same game state on different presentation frames.
- Tomba! 2 narration and opening-field comparisons converged at their declared checkpoints except for
  named PRNG, callback-ring, stdio, and render-cache/OT differences; those observations were used to
  diagnose renderer ownership rather than certify whole-game parity.
- The software-GPU oracle showed the void scene contains a black fill plus a semi-transparent textured
  swirl, character, and text, while the cliff scene contains the complete sea tiles. Those observations
  corrected native scene-selection behavior.
- A later Tomba! 2 "interactive" scan held input while the character remained in a scripted caught
  pose. It reconfirmed still-state convergence only and explicitly did not prove player-control
  behavior.
- A 2026-08-28 Spyro oracle boot reached 120 fields and exited cleanly while retaining five persistent
  stack-only byte differences and one registered owner never reached. This is limited boot evidence,
  not whole-game equivalence.

These are evidence facts, not justification for exposing a reference engine in the product.
Implementation keeps the still-useful mechanisms in separate test targets and revalidates them
against the production executor's `Core` state.
