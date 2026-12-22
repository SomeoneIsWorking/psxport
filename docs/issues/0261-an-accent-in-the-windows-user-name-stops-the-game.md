---
id: "0261"
title: An accent in the Windows user name stops the game
status: investigating
symptom: the Windows program can crash at its start, or not find a disc, when the user's name or a folder has an accent
state_items: []
tags: [windows, first-run]
created: 2026-12-22
updated: 2026-12-22
---

SDL gives file names in UTF-8, and a `std::filesystem::path` made from them reads them in the system's code page. A folder
such as `C:\Users\René` then becomes a name that does not exist, or one that cannot be converted at all, which throws.
Seen in another port (benefactor 0062) under Wine.

## Fix

`cmake/windows.manifest`, linked into every product by `psxport_add_product`, makes UTF-8 the program's code page
(Windows 10 1903 and later), so every narrow name is UTF-8 with no conversion at each call.
