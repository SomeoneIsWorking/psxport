---
id: 0282
title: Controls that suit each game on keyboard and mouse, controller and touch, and can be changed
status: in-progress
created: 2026-12-24
---

# 0282: Controls for keyboard and mouse, controller and touch

Player report 229256 (RecompLauncher, 2026-12-24, C-12 v0.3.3 on Windows): fine with a controller, poor with keyboard and
mouse. Actions sit on J, K, L and I; no way to change the keys was found; the story text did not go on with Space, Enter or
Backspace.

## What HEAD does

All three hold for every game, because the keys are the framework's (`runtime/psx/input/input_binding.h`
`kKeyboardBindings`): one fixed table, Cross K, Circle L, Square J, Triangle I, Enter Start, and no setting reads or changes it. Mouse
buttons press nothing, even in games whose camera turns with the mouse. K would have moved the story text on. P (pause), full stop (frame step)
and B (bug report) are read beside the table.

## Decided by the user, 2026-12-24

Each game gets keyboard and mouse controls of its own, planned as if it had been made for a PC from the start: not controller
buttons spread over the keys. An on-foot game, a racer, a fighter and a party game each want a different scheme, and the
choice of keys is left to the port. Every key and mouse button can be changed. A button prompt shows the key that is really set while the
player is on keyboard and mouse. C-12 is first; the others follow with their releases.

Added by the user the same day: the controller and the touch screen are gone through with it, for each game.

- **Controller**: what a player of today expects in that kind of game (the camera on the right stick, the triggers to aim and
  shoot), with every button changeable. In C-12 the left trigger aims as the right mouse button does.
- **Touch**: the buttons that game needs, well placed and large enough, a drag for the camera where it has one, and buttons that can
  be moved or changed. C-12 gets an aim button under the same rule.
- **Prompts** show what is really set, for the device in use.
- Standing decisions keep: the right-stick camera with an inversion setting of its own, the mouse's inversion apart from it, and L2 and R2 free
  for other uses.
- It starts with a short list for each game of what is wrong or missing, read from the mapping tables and the touch layouts, and is
  fixed in the same order. Touch is checked in small tests or a phone-sized window, not in long play.

**A page for each game first** (added by the user the same day). Before a game's controls are designed, its manual and move list
are read, and what its decomp says about its actions, camera, aiming and context buttons. A short page, `docs/controls.md` in the title,
then says what the player does from moment to moment, which actions happen together, which are rare, and what is held or
tapped. The controls follow from it, and it gives the reason for each action's place. A table of keys without the page is not
done.

**Beyond remapping**, a maybe of the user's: play made for a PC and play made for touch, where that makes the game better. Examples from the
coordinator, not the user: the mouse aims directly, number keys pick a weapon, a tap on an enemy targets it, a tap on a
menu entry picks it, a swipe does a move that needs an awkward combination. Each acts through the game's own actions, can be turned off, and
leaves the original controller play unchanged.

**Order.** C-12 complete first: page, PC, controller, touch. The user sees it, with pictures of the touch layout and the key list,
before any other game follows it. The other games' pages may be written meanwhile.

## Missing now, by game (2026-12-24, from the tables)

Every game: one touch pad for all, a PlayStation pad drawn on the screen (`touch_pad.cpp` `padConfig`: d-pad, four faces, four shoulders, Select, Start),
no stick, no camera drag, nothing can be moved; one controller table (`input_binding.h`), nothing can be changed; keys fixed until this
plan's key map lands.

| game | camera on the right stick | mouse look | also |
|---|---|---|---|
| C-12 | yes | yes | aim on R2, fire on Cross: neither is on a trigger as a shooter's is |
| Spyro 1/2/3 | yes | no | |
| Toy Story 2 | turn only | no | |
| Vagrant Story | yes | yes | |
| Crash 1/2/3, Tomba! 1/2, Spider-Man 1/2 | none | no | analog movement; Spider-Man's camera to be read |
| CTR, Crash Bash, Tekken 3, Mega Man X4 | none, none wanted | no | read as digital pads; the racer has no trigger for throttle and brake |

So a layout binds **actions**, not buttons. Each presses one PlayStation button, and several may press the same one: C-12's Fire,
Use and Confirm are all Cross, on three keys. The same table is to hold each action's controller button and touch control.

C-12's scheme, shared with its third-person shooter mod (psx-c12 plan 0009), which changes only what Aim does:

| input | action |
|---|---|
| W A S D | move |
| mouse | look |
| left button | fire |
| right button, held | aim: the game's own first-person aim; third-person aiming with the mod on |
| middle button, Q | second attack |
| Shift | lock on, strafe |
| E | use, push and pull, confirm |
| Space | confirm in menus and story text |
| C, Ctrl | crouch |
| F | shield |
| wheel | next weapon |
| Tab, Enter | inventory, pause |

## Design

1. **Space and Backspace.** Space also presses Cross and Backspace also presses Circle, in every game. The keys of
   before go on working.
2. **`KeyMap`** (`runtime/psx/input/key_map.*`), owned by `HostInput`, replaces the table: for each PlayStation button up to
   three inputs: a key, a mouse button or a turn of the wheel. It is saved in the settings file by name. The prompts show its first
   input. A key given to one button leaves the other it was on.
3. **Changing them.** The menu document fills `#key_bindings` with one row for each button; the row waits for the next key
   or mouse button, Esc leaves it as it was, and a last row puts the defaults back. The framework's menu gets a Controls tab, a title's menu a Controls page.
4. **Layouts of a game's own.** `GameRuntime::keyLayout()` declares each title's actions, their names and their keys.
   A title that declares none keeps the framework's keys until its turn comes.
5. **Enter** stays Start. Where a screen waits for Cross and Start does nothing (C-12's story text), the title makes Start go
   on too.
6. Pause, frame step and bug report give way to a key the player binds.

## Progress

- 2026-12-24: recorded, and the user's design added. The key map, the Controls page and C-12's first layout are written, not yet run.
