---
id: 0348
title: The whole picture memory was read back every frame
status: resolved
created: 2027-01-01
updated: 2027-01-01
---
# 0348 - The whole picture memory was read back every frame

Two reports of Tomba! 2 on 2026-12-31 (psx-tomba 0200): presents 8 and 25 ms apart in turn while moving in the mine.

Cause: since c74176db (HD texture packs, 2026-12-30) `FramePresenter` handed `TextureReplacements::track` all of `DeviceVram::all()`. That
resolves 1024x512 from the image at the render scale and waits for the GPU, each logic frame, in every title and with no pack installed.

Fix: `track` takes the `DeviceVram` and reads it only when a changed set of packs has to be matched again. In the reported scene the `vram`
channel shows no read-back any more, where there was one a logic frame.
