---
id: 0277
title: Windows ran every game on the interpreter
status: resolved
symptom: the Windows build of a game needs far more CPU than the Linux build on the same machine; frame rate stalls on Windows; no recompiler line at run end
state_items: S013
tags: recompiler,windows,performance
created: 2026-12-24
updated: 2026-12-24
---

# 0277 — Windows ran every game on the interpreter

**Cause.** The x86-64 backend emits System V calls, and Windows uses another calling convention, so the backend was
left out of Windows builds and every guest instruction there was interpreted.

**Fix.** Translated blocks and the helpers they call carry the System V convention on Windows too
(`PSXPORT_JIT_CALL`, `jit_context.h`); llvm-mingw converts at each crossing. The executable mapping already had a
Windows path.

**Shown.** CTR's `arcade-crash-cove-drive.pad` over 6,900 fields under Wine: the Windows program's trace agrees with
the Linux interpreter's at all 485,187 checkpoints. The run took 155 s; the released v0.3.3 took 221 s.

Toy Story 2's first level under Wine, unpaced: 33.3 logic frames a second with the released v0.3.5, 54.1 with this
(the game needs 30). Paced, the busiest thread went from 67% to 46% of a core.

A title whose game code is mostly native gains little: Tomba! 2 runs 15,600 guest instructions a frame. Its player
report is 0278.

**Not shown.** A real Windows machine; only Wine was available.
