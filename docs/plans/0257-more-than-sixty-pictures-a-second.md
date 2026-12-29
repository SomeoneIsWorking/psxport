---
id: 0257
title: Interpolation above 60 pictures a second
status: planned
created: 2026-12-22
---

# Interpolation above 60 pictures a second

The user (2026-12-22): our interpolator can easily run higher than 60 too. The setting becomes a rate (60, 120, the
display's own) in place of on and off, for every title that interpolates.

What the code already gives: `ReplayFrame::replay(core, t, capture)` draws the scene at any `t`, and a logic frame of n
fields asks for n - 1 of them. What counts in whole fields and has to count in presents:

- `ReplayFrame::beforeDraw`: k/n becomes k/(n * s), s the presents a field; `kMaxInBetweens` and the captures grow.
- `FramePresenter::presentRecords`: the j-th present's `t`, the latency and `covers()` are in fields.
- `FieldCadence::parts` and the pacer: a present every 1/s field, while guest time still advances by whole fields.
- The title's own motion: effects that step once a field and cut rules written for one in-between.

Cost: each in-between runs the title's draw code once more, so 120 on a 30 fps game is three replays a frame in place
of one. Measure it on the Ally before the default changes. A display that is no multiple of 59.82 Hz needs presents
timed to it, not to fields. The 60 fps titles (Tekken 3, Tomba! 1, Mega Man X4) have no interpolation today and
would need one of their own.

OpenPete (MIT) does this up to the display's rate and describes how it spreads the pictures when it misses some:
`docs/src/user/graphics/smoothness.md` there.

Players this would help (2026-12-24): one on a 165 Hz screen (issue 0275) and one on a 100 Hz screen (issue 0278). 60 pictures
a second divide into neither, so each stands for a changing number of refreshes even when none is late or skipped.
A player of Crash asked for up to 120 (RecompLauncher 243020, 2026-12-29).
