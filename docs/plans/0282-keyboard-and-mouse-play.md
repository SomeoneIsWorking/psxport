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

**How far actions go** (user, 2026-12-30). A move the game does with a stick direction and a button stays that way: it gets no key or button of
its own only because it can be named as an action (Spider-Man's web moves). The exception is touch, for a move too hard to do there without
one (Mega Man X4's dash jump).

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

1. **Actions.** `GameRuntime::keyLayout()` declares a title's actions: the name, the PlayStation button each presses (or an action
   the title does itself, such as picking a weapon by number), its keys and its controller button. A title that declares none keeps the
   framework's keys and buttons until its turn comes; those gained Space and Enter to go on, Backspace to go back.
2. **`KeyMap`** (`runtime/psx/input/key_map.*`), owned by `HostInput`, holds what the player set: keys, mouse buttons and wheel turns, and
   controller buttons, saved by name in the settings file. A key given to one action leaves the other it was on.
3. **Changing them.** `KeyRows` (`runtime/ui/key_rows.*`) fills `#key_bindings` of a menu document: a row waits for the next key, mouse button or
   controller button, Esc leaves it as it was, and a last row puts the defaults back. A title with a `menu.rml` of its own needs that element.
4. **Touch.** `GameRuntime::touchLayout()` declares a title's touch buttons (`touch_layout.h`): place, size, picture, and whether a tap keeps the button
   on. The player moves and resizes them; the buttons come up on the first touch.
5. **Prompts** show the first key or button set for the device in use. A title whose prompts are pictures of its own names them (`OutlineGlyphs`).

## Progress

- 2026-12-24: recorded, and the user's design added.
- 2026-12-24: the framework's part and C-12, complete: its page (`psx-c12/docs/controls.md`), keys, controller, touch layout and prompts. Seen
  in the first street on the Ally: every key and the wheel, changing a controller button, the touch buttons, their moving, aim that stays on after a tap, the camera
  drag and the left trigger. Not tried: a real phone, a real mouse in the hand, Windows.
- 2026-12-24: the user looked at C-12 and is content with it. Seeing Cross, Circle and L1 listed on Tomba! 2's page: the menu maps actions, not
  PlayStation buttons. A game without actions of its own has no key rows until it declares them.
- Next: a page and a layout for each other game, with its release.

**Touch and the gauges** (2026-12-24): no control covers the game's own display. While touch shows, gauges stay at their 4:3 place
(`psx::present::hudMargins`), the stick stands in the margin beside it, and each title checks its own.

**Few touch buttons** (the user, 2026-12-24): C-12 had too many, and its crouch picture did not read as one. A layout keeps what play
needs, about five for the right thumb. One button does every action the game has on the same pad button; a button that means something
only sometimes is away until then (`GameRuntime::touchButtonsShown`); a rare one is off until the player adds it (`TouchButton::spare`).
The port's menu has no button of its own: the game's pause menu leads to it. A camera that turned by buttons turns by drag instead.

**The top left corner is the game's** (2026-12-24): no touch control stands there, so a gauge
at the top left stays at the picture's edge beside touch (`HudRow::Top`); the other corners hold controls, so theirs stay at the 4:3 place.
