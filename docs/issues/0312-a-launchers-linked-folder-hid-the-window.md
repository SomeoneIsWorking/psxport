---
id: 0312
title: Started by a launcher from a linked folder, the port closes without a window
status: resolved
symptom: started by RecompLauncher on Bazzite, the port exits with code 0 after about a second and never shows a window
state_items: []
tags: [launcher, linux, config]
created: 2026-12-28
updated: 2026-12-29
---

Reported by the author of pull request 70 (2026-12-27; Vagrant Story v0.4.2, ROG Ally X, Bazzite). On 2026-12-28 the user
asked for it to be checked, and plans to carry it to the other projects too.

Cause, read in the code: `runtime/psx/config/config.cpp:Config::fromEnvironment` compares `APPDIR` as the launcher spells it
with `executable_path()`, the kernel's resolved name. On Bazzite `/home` links to `/var/home`, so the two differ, the run is
not taken as packaged, and it becomes the hidden tool run. An AppImage started directly mounts under `/tmp` and is not hit.

Review of the pull request: the whole diff is 7 lines in that function and touches no build file or pin. It resolves
`APPDIR` with `canonical` first; a missing or foreign folder still names no package. The fix is at the owner. It has no
test, and its author ran neither clang-format nor clang-tidy.

Landed 2026-12-28 with the contributor as author; hosted Linux CI compiled it. Not run here, and it has no test yet (plan 0313, step 3).
Titles get it by moving their psxport pin and releasing.

Other projects, searched for `APPDIR` on 2026-12-28: self-update, hotel-luigi and the Zelda installer already resolve both
sides; no other project compares it.

2026-12-29, the user asked for the better fix behind it. `packageAroundExecutable` (`config.cpp`) finds the package from the
folders around the running executable itself, on Linux as it already was on Windows and macOS: `APPDIR` is no longer read, so
the special case of the pull request is gone with it, and a link, a shortcut, PATH, an unpacked AppImage and a wrong or missing
`APPDIR` all find the same folder. A Windows link to the executable is followed to the real one. And a start that finds no
package no longer ends unseen: plan 0313.
