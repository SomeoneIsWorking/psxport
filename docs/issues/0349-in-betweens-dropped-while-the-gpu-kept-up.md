---
id: 0349
title: In-betweens were dropped where a frame has many draws, with the GPU keeping up
status: resolved
symptom: a 30 fps title with 60 fps on falls to about 30 pictures a second in some spots, mostly while moving; the game keeps its speed; no hidden run shows it
tags: pacing,present,interpolation
created: 2027-01-01
updated: 2027-01-01
---
# 0349 - In-betweens were dropped where a frame has many draws, with the GPU keeping up

Tomba! 2's mine (psx-tomba 0201).

Cause, in `RenderState::dropsInBetween` (`render/render_present.cpp`): an in-between was dropped when the GPU had not finished the last
present's build. That build starts one field (16.7 ms) before the question, and the render thread first spends its own time on it. So the GPU
had only the rest of the field: a slow processor in a frame of many draws left it a few milliseconds, and a GPU that needs 8 of its 16.7 ms
counted as behind. The rule holds for a shown window only, so no hidden run dropped a picture or said it would.

Fix: the GPU is behind when it has not finished the build *before* the last, which it has had for a field or more. Hidden windows still draw
every in-between, and now count in `[playcheck] late:` what a shown one would drop. `PSXPORT_DEBUG=present` prints when each build goes to
the GPU, how long it took to make, and each in-between's question with the last build's state.

## Numbers

Nine spots of the mine, Fedora PC, paced, 2560x1440, 137 in-betweens each. The times of builds and questions are measured; a model puts a GPU
behind them that needs D ms a picture. Share of in-betweens dropped, old rule to new, with builds taking twice this PC's time (a slower processor):

| spot (sector of area 1) | build p50 here | D = 8 ms | 10 ms | 14 ms | 18 ms |
|---|---|---|---|---|---|
| 19, the slope | 5.2 ms | 52 to 0% | 91 to 0% | 99 to 0% | 99 to 23% |
| 16 | 4.3 ms | 20 to 0% | 65 to 0% | 99 to 0% | 99 to 20% |
| 16, where the user reported it | 3.8 ms | 7 to 0% | 35 to 0% | 100 to 0% | 100 to 18% |
| 4 | 3.6 ms | 6 to 0% | 26 to 0% | 99 to 0% | 99 to 18% |
| 8 | 2.3 ms | 0 to 0% | 3 to 0% | 90 to 0% | 99 to 15% |
| 17 | 2.0 ms | 0 to 0% | 1 to 0% | 72 to 0% | 99 to 15% |

At 18 ms two pictures need 36 of a logic frame's 33.4 ms, so some have to go. At this PC's own speed neither rule dropped one.

**Not shown:** a shown window on a slow device. The Ally was in use, and the model's twice-as-long builds are an assumption.
