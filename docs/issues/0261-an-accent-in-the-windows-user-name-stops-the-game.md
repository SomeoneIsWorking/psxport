---
id: "0261"
title: An accent in the Windows user name stops the game
status: resolved
symptom: on Windows the program finds neither its disc nor its menu files when a folder's name has a letter outside the system's code page
state_items: []
tags: [windows, first-run]
created: 2026-12-22
updated: 2026-12-22
---

SDL gives file names in UTF-8, and a `std::filesystem::path` made from them reads them in the system's code page. A folder
such as `C:\Users\René` then becomes a name that does not exist, or one that cannot be converted at all, which throws.
Seen in another port (benefactor 0062) under Wine.

Tekken 3 v0.2.1 under Wine, code page 1252: a user named René reaches the setup screen and plays, as é is in that code
page. For a user named Łukasz the disc does not open ("failed to open CHD") and the menu has no files ("asset directory
not found").

## Fix

`cmake/windows.manifest`, linked into every product by `psxport_add_product`, makes UTF-8 the program's code page
(Windows 10 1903 and later), so every narrow name is UTF-8 with no conversion at each call.

Shown 2026-12-22 under Wine as Łukasz, from a folder and with a disc whose names have such letters: the new Tekken 3 and
Vagrant Story packages reach play. Not seen on real Windows.

## Later

target-platform has a shared manifest since `1689aa0`. When its pin next moves: drop `cmake/windows.manifest` and what
links it, and call `target_platform_utf8_manifest(${target})` in `psxport_add_product` after `enable_language(RC)`. The
new pin rebuilds the Windows library prefix once. cpp-build from re-harness `9e093f9` needs target-platform `52ee8d9` or
newer, so a title's `build.lock` moves both pins together.

Wine 11 only: `GetEnvironmentVariableA` returns the UTF-16 length for a UTF-8 value, so a path with such letters given in
an environment variable loses its end (Lucent `config.cpp` reads them that way). A disc picked or dropped is not affected.
Reading the wide value in Lucent would avoid it.
