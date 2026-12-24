---
id: 0282
title: Keys that suit keyboard and mouse, changed in the options, with Space to confirm
status: in-progress
created: 2026-12-24
---

# 0282: Keyboard and mouse play

Player report 229256 (RecompLauncher, 2026-12-24, C-12 v0.3.3 on Windows): fine with a controller, poor with keyboard and
mouse. Actions sit on J, K, L and I; no way to change the keys was found; the story text did not go on with Space, Enter or
Backspace.

## What HEAD does

All three hold for every game, because the keys are the framework's (`runtime/psx/input/input_binding.h`
`kKeyboardBindings`): one fixed table, Cross K, Circle L, Square J, Triangle I, Enter Start, and no setting reads or changes it. Mouse
buttons press nothing, even in games whose camera turns with the mouse. K would have moved the story text on. P (pause), full stop (frame step)
and B (bug report) are read beside the table.

## Design

1. **Space and Backspace.** Space also presses Cross and Backspace also presses Circle, in every game. The keys of
   before go on working.
2. **`KeyMap`** (`runtime/psx/input/key_map.*`), owned by `HostInput`, replaces the table: for each PlayStation button up to
   three inputs, a key or a mouse button. It is saved in the settings file by name. The prompts show its first
   input. A key given to one button leaves the other it was on.
3. **Changing them.** The menu document fills `#key_bindings` with one row for each button; the row waits for the next key
   or mouse button, Esc leaves it as it was, and a last row puts the defaults back. The framework's menu gets a Controls tab, a title's menu a Controls page.
4. **Layouts of a game's own.** A title whose camera turns with the mouse declares defaults that suit it (fire on the left mouse
   button, and so on), read from what its buttons do. C-12 first.
5. **Enter** stays Start. Where a screen waits for Cross and Start does nothing (C-12's story text), the title makes Start go
   on too.
6. Pause, frame step and bug report give way to a key the player binds.

## Progress

- 2026-12-24: recorded.
