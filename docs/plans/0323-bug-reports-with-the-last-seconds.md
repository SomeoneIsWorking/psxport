---
id: 0323
title: Bug reports carry the last ten seconds, with sound
status: planned
created: 2026-12-29
---

# 0323 - Bug reports carry the last ten seconds, with sound

The user, 2026-12-29: bug reports get a short recording, in every project. For the next group of releases, after the user's open reports.

There now: the last second of presents (`runtime/psx/render/present_clip.h`, `PSXPORT_BUG_REPORT_CLIP`), 640x360, silent, attached as an APNG and not
shown in the form.

To build:

1. Lucent of 2026-12-29 or later. `lucent/clip_recorder.h` keeps the last 10 to 15 seconds, small pictures and sound, on its own thread, fed
   from where `PresentClip` takes its pictures and from the mixer's output. It replaces `PresentClip`; the APNG goes.
2. The shared form (bug-report 39213cb or later) gets the clip as `FormOptions::recording`, with `advance(seconds)` every frame, and
   `attachRecording` before the report is committed. `BugReportSession` owns both. A menu, a pause and the form itself are not recorded.
3. The pictures are read back without a wait: a present never stalls for the recorder, and a late picture is left out.
4. Cost, by perf-units, on the Ally and on the tablet: the shared example measured about a fifth more instructions on the Ally, which is too much for
   weak devices. The rate and the size drop there before the frame rate does; if it still costs play, recording is off by default there.
5. `recorded.json`, the inbox and `tools/` that read a report's `motion.png` take `recording.avi`.

Done when a report from a title shows its last seconds in the form in a real window, saves them with sound, and the cost is written here.

## Shared parts are ready (2026-12-30)

- Lucent 5083d63 has `anonymise(text)` (`lucent/privacy.h`): every log that leaves the machine goes through it.
- bug-report 4f3bc3a: the form names what goes along, and `showSaved(folder)`, called after Save, shows where the report lies.
- Both are pinned since 2026-12-30 (Lucent dc59e30, bug-report 28ccccb): the workspace's bug-report no longer built with the older Lucent.
  `showSaved` and `anonymise` are not called yet; that comes with this plan's recording work. The form's new line and its page after Save are looked at once.
