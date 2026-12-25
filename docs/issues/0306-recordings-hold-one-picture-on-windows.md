---
id: 0306
title: A recording made on Windows holds one picture while the sound goes on
status: investigating
symptom: a player's screen recording of a full-screen port shows a single frozen frame with running sound; the game itself plays on
state_items:
tags: windows, vulkan, present, sdl
created: 2026-12-26
updated: 2026-12-26
---

# 0306: A recording made on Windows holds one picture while the sound goes on

Reported for Crash 2 (psx-crash GitHub issue 4). All 574 frames of the player's 9.57 s video are the same picture.
Their PC has AMD graphics and Windows 11; the recorder is unknown.

- **Likely cause, not confirmed:** the ports open a borderless window that covers the screen. Without
  `VK_EXT_full_screen_exclusive` a Windows Vulkan driver decides by itself whether to take such a window into exclusive
  fullscreen, and a recorder that reads the composed desktop then keeps the last picture it was given.
- **Fix:** our SDL fork (5c0b02b38) makes every Windows swapchain with exclusive fullscreen disallowed, where the driver
  offers the extension. It covers every title.
- **Left:** it cannot be tried here, because no Windows PC with AMD graphics is at hand. The reporter's next recording
  settles it. If it still freezes, ask which recorder it is.
