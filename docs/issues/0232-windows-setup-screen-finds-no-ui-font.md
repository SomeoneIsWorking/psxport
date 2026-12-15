---
id: 0232
title: The first-run setup screen finds no UI font on Windows
status: resolved
created: 2026-12-15
updated: 2026-12-15
---
# 0232 — The first-run setup screen finds no UI font on Windows

A Windows player (psx-spyro issue 2, v0.2.0) saw the setup screen fail to open with "no usable UI font was found" although the
packaged font files were next to the exe.

## Cause

`FirstRunSetup::run` (`runtime/psx/host/first_run_setup.cpp`) left `setup_ui::ViewOptions::font_path` empty. setup-ui then
searches a fixed list of system font paths (`default_font_path`, `vendor/setup-ui/src/view.cpp`): Android, Linux and macOS
locations only, none for Windows. On Windows nothing matched, so the view refused to open, for each title in the selector.
The release zip does ship `assets/rml/FiraSans-Regular.ttf`, and the log shows the packaged asset directory was set before
setup ran; the setup screen simply never looked there.

## Fix

`FirstRunSetup::run` names the shipped `FiraSans-Regular.ttf`, resolved through `psx::ui::AssetSet` (the one asset-directory
owner), as `font_path`. An absent file falls back to setup-ui's system list.

## Evidence

No Windows machine. Cross-built `spyro_port.exe` (`--platform windows`); the v0.2.0 zip layout
(`Spyro_Classic_Collection/assets/rml/FiraSans-Regular.ttf` beside the exe) is what `AssetSet` resolves against
(`applyPackagedDefaults(package->assetParent)` runs before the setup screen). Linux build and run clean.
