---
id: 0254
title: Every title fits RecompLauncher properly, with its next release
status: planned
created: 2026-12-22
---

# Every title fits RecompLauncher properly, with its next release

The user (2026-12-22): the PS1 ports should fit RecompLauncher properly, and what other listed ports offer that ours
lack is worth a look. The rules are the RecompLauncher section of the `port-release` skill. Nothing is released for
this alone; each point goes out with a title's next release.

Listed: Spyro, Toy Story 2, Tekken 3, Spider-Man, Crash Bash, CTR, Mega Man X4. Submitted on 2026-12-23 at v0.3.0,
each passing the setup check on Windows, Linux and macOS: Tomba, Crash, Vagrant Story, C-12. The check reports Easy
Setup for C-12 and Vagrant Story only; Tomba and Crash need point 3.

1. `recomplauncher.json` in every download. Seen inside Spyro v0.2.2's zip only; releases before 2026-12-18 lack it.
2. `check.ids` with the serials each title accepts; none has a disc check.
3. Done 2026-12-23, out with each one's next release: Spyro, Crash, Tomba and Spider-Man list `games`, one entry per
   game with its own disc check, `args` and `saves`; their labels and inputs name `.cue` and `.bin`.
   All-optional discs do not count as Easy Setup. `args` is the disc image: since 0251 a disc argument starts its title.
4. `start.program` names the AppImage, not `AppRun`.
5. `settings` lists the main options from the settings file: aspect, resolution, 60 fps, full screen.
6. The site shows no macOS download although a zip exists. The zips are x86_64 and the site asks for Apple Silicon or
   universal; an arm64 or universal build is the likely fix, not confirmed.
7. `.cue` and `.bin` in the inputs, in the release that reads them (0244). For a `.cue` the launcher passes the `.bin`
   unless the label names `.cue`.

Competing ports of the same games advertise: save states and rewind (Crash 2, Vagrant Story), achievements (Vagrant
Story), texture packs and mods (Tomba, C-12), online play (CTR, Tekken 3, Mega Man X4), Android (CTR, Crash 2, Crash
Bash). Candidates, not decided. RecompLauncher's own achievements library is `elripalda/RecompAchievements` (custom
licence; read it first).
