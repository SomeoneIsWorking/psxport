# psxport — native/interpreter PlayStation port framework

This file is the canonical project-local authority for psxport. `CLAUDE.md` is a discovery symlink;
never edit it separately. The portfolio-wide native-port methodology lives in the shared
`dynarec-*` skills (on PSX the guest runs on psxport's own recompiler, with the interpreter as reference). Local
migration requirements, intent, factual capability state, ownership, and atomic work live in
`docs/migration.md`, `docs/project-goals.md`, `docs/project-state.md`, `docs/codemap.md`, and
`docs/issues/` respectively.

Before framework work, read `docs/workspace/PROTOCOL.md` (short), `docs/codemap.md` and `docs/features.md`.

## Product architecture is settled

psxport's intended product is a game-agnostic native/interpreter hybrid:

- verified native functions and subsystems execute in host code;
- every remaining guest instruction executes on demand on psxport's own guest executor: a
  recompiler that translates guest blocks to host code at run time, like DuckStation's, with the
  R3000 interpreter (`runtime/cpu/guest_executor.*`) as its reference and the path on any host
  the recompiler has no backend for; and
- the user's authenticated PSX image remains the player's own data. No build, package or release holds
  guest functions in any form: as C/C++, as object files or as translated code. Translation happens only on the
  player's device, by the port's own recompiler, from their own disc: as the code runs, and at setup for the code
  on a list the port ships, whose result is kept between starts (plan 0285, planned, not built).

The user decided on 2026-11-17 that psxport gets a recompiler like DuckStation's, to cut CPU use
(heat, battery). Lightrec had been removed on 2026-11-16 for its cache, invalidation,
executable-memory and per-host backend costs; the new recompiler is psxport's own, written to the
executor contract below, and answers those costs rather than inheriting them: every translated
block is invalidated through the one invalidation owner, executable memory is one bounded RAII
owner, and each host backend (ARM64 first for the Mac and Android, x86-64 for Linux and the Ally)
passes the same differential checks against the interpreter. DuckStation is a design reference
only: its licence (CC BY-NC-ND 4.0) forbids copying its code. Lightrec is not brought back. The
removed guest-source pipeline and `PSXPORT_ENGINE` selector are not extension points; there is no
player setting that picks an engine. Follow `docs/migration.md`; do not add another derived
guest-source feature or static compatibility path.

On 2026-12-24 the user decided on the preparation step for every port on a recompiler. The shipped list holds
addresses, counts and facts, never code or bytes of the game. An entry is the loaded image's identity and the
address. Prepared code obeys the executor contract and the one invalidation owner as any block does, and is void
for another port version, disc image or processor.

## Executor contract

The executor runs directly on `Core`'s architectural state (GPRs, HI/LO, PC, CP0, the GTE): there is
no second register file to synchronize. The product loop is:

`execute within a budget -> bounded exit -> handle host/native/device work -> resume`

- Guest code is read from guest memory as it runs. Every load and store goes through `Core`'s memory
  API, so owner tracking, vertex places and executable-write notification see each one; a
  hardware-register access first commits the guest time elapsed in the segment.
- Branch and load delay slots are architectural: a load's value reaches its register after the next
  instruction, and a stop lands every load still in flight before host code reads `Core`.
- Blocks keep the classic recompiler shape so dispatch and writer attribution stay stable: a block ends
  after an unconditional jump's delay slot, at a SYSCALL or a Status/Cause write, or at a taken
  branch that leaves it. Each block entry is where native dispatch, the requested guest return and
  pending work are checked.
- One live `Core` owns one executor. No process-global active core, register pointer, current image
  tag, override table, clock, or invalidation target may select a different instance implicitly.
- Before a native override, HLE/device callback, interrupt/exception handoff, frame/VSync boundary,
  thread yield/exit, budget exhaustion, or fault is observed by host code, all guest-visible state and
  elapsed instructions are committed to `Core`.
- Execution returns a typed result containing the reason, current guest PC, and consumed budget.
  It never unwinds a C++ exception through a guest segment (`SideEffectJournal::GuestExecutionScope`).
  Budget exhaustion is an ordinary bounded exit; an unknown instruction or an instruction fetch
  outside main RAM and the scratchpad is a named fault.
- Host frame, task, and BIOS/HLE owners request exits through this contract. They never fast-forward
  guest simulation or manufacture a phase/timer/scene state to escape guest code.

## Image-scoped native calls

An address alone does not identify PSX code because overlays reuse ranges. The runtime key is the
active authenticated image/module identity, its load generation, and guest address.

- A normal guest call resolves that complete key and invokes the native override when one is active;
  otherwise it enters the original guest body on the interpreter.
- An original call from inside an override suppresses only that exact override key for the dynamic
  extent of one call. Nested calls continue to honor all other overrides, including a different image
  at the same guest address. Suppression state is per-`Core`, bounded, and restored on every typed exit.
- Loading, unloading, or replacing a module increments its generation and makes stale override keys
  unreachable. Equal addresses in resident code and two overlays must be independently testable.
- Installing, removing, or replacing an override advances the dispatch epoch, so no cached dispatch
  decision outlives it.
- An override key names a function entry that guest code reaches by `jal`/`jalr`. A label inside a
  function body that guest code reaches by `j` or by falling through is never an override: the
  override returns to its entry `r31`, which a tail jump does not set, so execution resumes at the
  jumping stub and re-enters the label after its own epilogue ran. Own the enclosing function and
  reproduce the labels as arms of its loop (Tomba! 2 `FUN_8003BCF4`, 2026-09-17).

All writes that can modify executable bytes use one invalidation owner. CPU stores, DMA, CD/module
loads, decompression into executable RAM, debugger writes, and savestate restore report normalized
guest ranges after the write becomes visible. The owner invalidates any derived image-generation
decision and every recompiled block over the range. Positive changed-byte and controlled no-change/out-of-range
tests are required; a diagnostic that only prints on invalidation is not evidence it scanned anything.

## Structure is part of correctness

Use `docs/codemap.md` as the placement authority. The target CPU integration is split by ownership,
not accumulated in `Core`, the boot composition, `dispatch.cpp`, or a replacement god class:

- `runtime/cpu/guest_executor.*`: the R3000 interpreter and bounded execution;
- `runtime/cpu/execution_exit.*`: typed exit reasons and budgets;
- `runtime/cpu/image_identity.*`: authenticated resident/module identity and generation;
- `runtime/cpu/native_dispatch.*`: image-scoped overrides and one-call original dispatch;
- `runtime/cpu/invalidation.*`: normalized executable-write notification;
- `tools/oracle/`: separately built reference emulator, never a product dependency.

Names are target ownership, not permission to add empty forwarding files. Each class owns one cohesive
concept, receives explicit dependencies, has bounded RAII lifetime, and exposes a narrow API. The host
entry point composes owners and does not absorb their implementation. Before extending an existing
1,200-line source, split the touched responsibility.

## Never duplicate declarations or policy

Include the owning header. Do not redeclare another module's function at a call site, and do not copy
an ABI declaration, state-transfer formula, dispatch rule, memory mapping, or config parse into a test
or diagnostic. Tests exercise production seams. A circular include is a boundary defect to resolve,
not permission for a local forward declaration.

Removing or changing a public framework function requires searching every PSX consumer, not only this
repository. Game repositories are part of the caller set even though psxport remains game-agnostic.

## Configuration and diagnostics

Configuration has one owner. It ingests CLI, environment, settings, and live diagnostic changes,
validates them, and passes typed immutable values to subsystem constructors. Product modules do not
call `getenv`, read config files, or infer execution mode. There is no CPU-engine setting: the
gameplay executor is the recompiler wherever the host has a backend, the interpreter otherwise, by
construction. A test oracle is selected by building/running a
different test target, not by a gameplay CVar or menu choice.

All product logging goes through Lucent. Use `lucent::info`/`warn`/`error` for normal-run messages and
`lucent::debug(channel, ...)` for opt-in diagnostics. Never wrap a log call in an `if`; the logger owns
channel filtering. Never call `printf`, `fprintf`, `std::cerr` or platform debug-print APIs from
product code. Build expensive non-logging diagnostic data only behind an
interned Lucent channel check, and emit one line per call site.

The runtime logs its work at run end (blocks translated/executed, fallbacks by reason).

## Reverse-engineer first

Decompile before changing a mystery guest address, offset, state field, call boundary, or overlay
identity. Use Ghidra and the game's binary/runtime evidence; single-instruction disassembly is a
spot-check, not a substitute for behavior recovery. Keep still-valid binary facts in the appropriate
game repository or `docs/migration.md`. Static generated C is not the new reference and must not be
regenerated, built, or run as migration evidence. New comparison evidence comes from the original
binary, an independent emulator/hardware trace, or a separately built test oracle.

**Decompiling guest code to readable C is a TOOL, not a per-title project.**
`tools/decomp_pipeline.py`, reached from a title as `external/psxport/tools/decomp_pipeline.py`, takes
an admitted PS-X EXE or overlay and a list of guest entry addresses (`--target`) or addresses to ask
questions of (`--callers`, `--refs`, `--function-at`), and returns a function inventory, decompiled C
and the answers under a git-ignored `scratch/` path. `docs/workspace/GHIDRA.md` has the one command
and the refusals. Three obligations belong to that tool and are not re-derived per title:

- **Its exit code is not the result.** Read `body present` on every target. A body that Ghidra
  produced can still be missing everything after a call, which reads as a finished function and is
  not one; the tool refuses that case and names it. Never report a decompilation without its
  body-presence column.
- **A per-title load base is DATA**, an entry in `tools/decomp/manifest.json`, cross-checked against
  the image's own PS-X EXE header. Not a constant in a title's code, and not a Ghidra import base
  copied from another title. A wrong base imports cleanly and puts every function at a plausible
  address that is not the one the documents name.
- **One Ghidra at a time.** The pipeline takes `coord/locks/ghidra` and bounds the heap, because a
  Ghidra analysis of a RAM dump costs 1-2 GB on a machine with ~2 GB free and several agents
  building, and an OOM-killed build is reported to its owner as a false red.

**READ A GAME WITH IT INSTEAD OF ONE ADDRESS AT A TIME — three commands, from the title's root.**

    T=external/psxport/tools/decomp_pipeline.py; I=scratch/assets/<title>/<image>
    uv run --frozen python $T --image-name spyro2 --image $I \
        --target 0x80044504 --callers 0x80044504 --refs 0x800A11E4 \
        --function-at 0x80044AE0 --out env-assets/decomp/spyro2

Many addresses per run; one Ghidra launch. `--list-titles` prints the images the manifest knows
(Spyro 1/2/3, Toy Story 2 and its `LEVEL*`/`MEMORY`/`FMV` overlays, Vagrant's `.PRG`s and the rest),
so a title that is "not supported" is usually a manifest entry that does not exist yet — a data edit,
not a code change.

- **The first run for an image ANALYZES it (tens of seconds to minutes); later runs REUSE it**
  (`-process -noanalysis`) and take seconds. The analyzed project is kept under the CONSUMING
  repository's `env-assets/ghidra/<image>/<sha256>/`, keyed by the image's SHA-256 so a different region
  or revision can never answer as if it were this one. Every run prints its mode and its wall time;
  `--fresh` discards and re-analyzes. Reading a title address by address with `tools/disasm.py` costs
  what the first analysis costs, once per question.
- **A reference count is ANALYZER SCOPE, not runtime execution.** `--callers` is the code references
  the analyzer holds, `--refs` adds the data references with each site's access (read/write/control)
  and its enclosing function. An address outside the program's memory is answered as *outside memory*
  and never as a bare "0 references", and every count is printed with the range and the function
  count it was drawn from.
- **`--function-at` is how you find out an address is not a function.** A PC inside a body is
  reported as a label inside its enclosing function rather than carved into a second, overlapping
  function — the workspace's signature failure, which the tool refuses by name.

Decompiled C is a reading and porting aid. What ships is a hand-written native override; nothing
here may become a build input or a precompiled guest corpus.

Native overrides are deliberately owned behavior or proven service boundaries, never repairs for a
missing MIPS semantic. Fix instruction behavior in the interpreter. A readable port
uses named types and state transitions; opaque guest-memory soup is not complete merely because it
runs.

## Faithful behavior and presentation

The completion bar is the game played: correct behavior, rendering, audio, input and timing in real
gameplay, checked by running it and looking — not boot, a logo, a trace, or a counter.

Widescreen is a deterministic projection/viewport/scissor change that renders additional geometry.
It never stretches the final image or samples adjacent frames/content to decide coverage. Temporal
interpolation is separate and may blend only matching source geometry with explicit provenance.

## Build and repository hygiene

Agents configure C++ verification builds with Clang and confirm the build metadata names Clang. The
project remains compatible with its supported GCC, Clang, and AppleClang toolchains. Touched C/C++ is
formatted with the tracked `.clang-format` and linted with the tracked `.clang-tidy`; do not suppress
or weaken diagnostics.

There are no unit tests, gates or verifiers; a passing test is not evidence, the running product is.
Agents build with Clang (`uv run --frozen python tools/build.py`). `./run.sh` belongs to players and is not an agent command. Project automation is Python; `run.sh`
is the only allowed shell launcher. Build products belong under top-level `build/`; run artifacts go
under the gitignored `scratch/`, never `/tmp`. Never issue raw `rm`; use the scoped cleanup tools.

Never commit game discs, executables, generated guest corpora, BIOS files, logs, or machine-specific
absolute paths. The user supplies game assets at runtime, with explicit path first, environment/`.env`
second, and repo drop-in last. A fresh product must not require Ghidra or any translator but its own recompiler.

The code is not migrated merely because these plans are coherent. Implementation is complete only
after it builds on the integrated tree, works in the running product, and the operator commits and pushes
the milestone on `main`.
