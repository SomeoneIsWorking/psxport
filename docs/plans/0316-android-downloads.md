---
id: "0316"
title: "Android downloads of the PS1 ports"
status: planned
created: 2026-12-29
updated: 2026-12-31
---

A player who was told the Crash port runs on Android found no APK in the releases (2026-12-29). The user wants to know what stands between the ports and a download.

There: the APK build of every title (`docs/android.md`), touch controls, the disc picked on the device, the recompiler's ARM64 backend.

Missing:

1. A signing key for the ports and a release build with it; the key stays on the maintainer's PC, so APKs are built and signed there and added to a release by hand.
2. The menu by touch, and progress while the disc is copied (`docs/android.md` Open).
3. A run of each title on a real device: speed, heat, sound, touch, coming back from the background.
4. Coming back where the player left after Android has killed the game: plan 0338.
5. The version-free name and the APK in each release's file list and README.
6. Our SDL branch `psxport/release-3.4.20` takes the fork's `e866bb30` (branch `android-port/release-3.4.20`): a lost
   Vulkan surface is replaced once, after its swapchain, and only when the app is back in the foreground. Without it
   the picture can be lost after an app switch.

One title first (Crash), then the others.
