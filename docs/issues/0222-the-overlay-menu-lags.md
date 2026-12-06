---
id: 0222
title: The overlay menu lags
status: resolved
created: 2026-12-06
---

# 0222 — The overlay menu lags

User, 2026-12-06, on the Ally (1920x1080 sink, Tomba! 2, fps60, ires 0): the RmlUi overlay menu lags.

The overlay menu (ESC, Guide or L3 + R3) is `runtime/ui/` on RmlUi, updated by `RmlOverlay::newFrame` once per
present from `DisplayPresenter` and drawn by `RmlOverlay::recordGpu` into the sink pass (`RenderState::recordScreen`).
The guest keeps running under it; the menu holds the pads and keyboard (`HostInput`).

Measured with the `op overlay-update` and `op overlay-draw` lines (`PSXPORT_DEBUG=perf`, docs/presentation.md),
Tomba! 2 town, unpaced, ires 0, sink 3840x2160:

- The Mods pane's rows of parts (`TitleSettingRowBinding`) wrote their separator as `&#183;`. `set_markup` compared
  that markup with `GetInnerRML()`, which gives the decoded `·`, so the guard never matched: while the pane was shown
  its six rows were reparsed, laid out and their geometry compiled again on every present.
- `RmlRenderInterfaceGpu::CompileGeometry` made two buffers per geometry and uploaded each in its own command buffer
  and submit: a navigation run of about 40 key presses made 1098 to 1314 upload submits.
- Every shown row and readout serialized its element (`GetInnerRML`) every present to see whether it changed.
- Not the cause: `newFrame` runs once per present, in-betweens included, and a key is handled when the events are
  drained after a present, so its change is laid out and drawn at the next present.

Fix: the separator is the UTF-8 `·` (`RML_TEXT_SEP`); a row's value and the readouts are `LiveText`, which compares
against the markup it last wrote; RmlUi's geometry is staged as one buffer per geometry and a frame's new geometry
goes up in one copy submit at `EndFrame`, ahead of the frame's own submit.

Resolved 2026-12-06 on the Ally, two runs a side (base, fix):

| recipe | line | base | fix |
|---|---|---|---|
| menu open, navigating (Display, Mods, Debug) | overlay-update p99 insn/call | 2,686,975 (both) | 206,847 (both) |
| | overlay-update total insn | 129.8M, 130.0M | 62.9M, 62.9M |
| | overlay-draw p99 insn/call | 5.38M, 3.38M | 2.43M, 2.10M |
| | geometry upload submits | 1098, 1314 | 22, 22 |
| | text rewrites | 167, 167 | 31, 31 |
| menu open, still | overlay-update insn/call | 77,823 (both) | 70,984, 71,212 |
| | overlay-draw p50 insn/call | 421,887 | 397,311 |
| | geometry upload submits | 0 | 0 |
| menu closed | overlay-update insn/call | 53,822 | 53,785 |

A logic frame there is about 50M instructions. The draw counts per run differ because the offscreen sink gives a
swapchain image to only some presents.
