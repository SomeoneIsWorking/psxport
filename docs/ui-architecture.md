# The overlay UI — component model, and why there is only ONE stack

This page is psxport's authority for UI ownership. The boundaries follow psxport's lifecycle,
headless-operation, content-authoring, and testability requirements; the codemap decides placement.

## Where it lives

    runtime/ui/rmlui_overlay.{h,cpp}      one Game's overlay: fonts, context, LoadDocument, SDL
                                           event routing, the GPU record call. Knows no elements.
    runtime/ui/rmlui_library.{h,cpp}     one Rml::Initialise per RenderDevice: render and system
                                           interfaces, context names
    runtime/psx/rml_text.{h,cpp}        the DATA -> RML markup encoder
    shared/bug-report (bug_report::Form) the B-key bug report form: a modal document the overlay
                                           hosts in the menu context (showBugReport/closeBugReport);
                                           while open it takes every event, ESC included, and
                                           typingText() keeps P / '.' / B from firing as commands

    runtime/ui/ui_event.{h,cpp}            ScopedEventListener — registration IS lifetime
    runtime/ui/ui_component.{h,cpp}        Component base + set_text(), the ONE data->DOM boundary
    runtime/ui/ui_assets.{h,cpp}           asset resolution that refuses to report success
    runtime/ui/mod_row_model.{h,cpp}       what a row MEANS (the Mods toggle/adjust tables)
    runtime/ui/title_debug_rows.{h,cpp}    the Debug and About tabs generated from the title's TitleDebugMenu
    runtime/ui/update_rows.{h,cpp}         a release's updates: notice, button, switch, what is new (docs/updates.md)
    runtime/ui/preset_rows.{h,cpp}         Vanilla, Modern, Reimagined: the first option and its page (docs/config.md Presets)
    runtime/ui/menu_row.{h,cpp}            one <select-button> + its binding (incl. a title's stepped integer setting)
    runtime/ui/menu_pane.{h,cpp}           one tab's page of rows
    runtime/ui/menu_tab_bar.{h,cpp}        the <tab> row and which one is selected
    runtime/ui/menu_readouts.{h,cpp}       the live video line, the debug status and the title's readouts
    runtime/ui/menu_document.{h,cpp}       the tree over the title's menu.rml, else assets/rml/menu.rml

    assets/rml/menu.rml                    the document — CONTENT, shipped, per-game
    assets/rml/menu.rcss, rml.rcss         the stylesheets — no CSS lives in C++

This replaced a single 592-line `rmlui_overlay.cpp` holding RmlUi setup, tab selection, row value
formatting, the `Mods` ladders, the dev warp, the readouts, focus navigation and the SDL key switch.

## Component decisions

1. **A component owns its subtree.** Destroying a component
   tears down its children and every listener it registered. `RmlOverlay::shutdown()` now drops the
   component tree *before* `Rml::Shutdown()`; the old code deleted its listener objects *after*,
   and never called `RemoveEventListener` at all.
2. **Scoped event listeners.** `OnDetach` nulls the element, so a
   listener outliving its element is inert rather than dangling.
3. **State as a pseudo-class, not a C++ bool or a `class`.** `class` is the document author's namespace; a runtime `SetClass`
   writes into it. **Naming trap:** `:active` is an RmlUi BUILT-IN meaning "mouse held down"
   while a press is held. A pane's visibility is therefore `:shown`, never `:active`.

## Authored DOM ownership

psxport components adopt elements already authored by `assets/rml/menu.rml`; they do not construct
the DOM in C++. The method is therefore named `adopt<T>(element, args…)`.

The reason is the framework/game seam: **the menu's structure is CONTENT.** A game ships its own
`menu.rml`, and psxport hard-coding Tomba!2's six tabs in C++ would be the framework knowing a game
— the framework/game coupling the link boundary exists to prevent.

The two generated exceptions are the Debug tab's `#title_debug` and the About tab's `#about`:
`TitleDebugRows` fills them from the running title's `TitleDebugMenu` before the panes adopt their
rows, so every title gets its own warps, readouts, sound test and About lines with no title text in
`menu.rml`. Row ids are `debug:<verb>:<param>` (a stepped parameter) and `debug:<verb>` (run). A title with a warp
catalogue gets a Warp section first, under the heading only its pickers fill (the hidden `warp` verb is in no section): `debug:warp:<level>` steps one picker among the places under the pickers above
it (stepping resets the pickers below), and `debug:warp` (Go) sends `warp <i>/<j>/<k>`.

## ONE stack, not two — the ImGui decision (2026-08-06)

Shipped UI and developer tooling have different lifetimes, audiences, and headless requirements, so
they do not share a presentation owner. psxport currently needs no second graphical developer stack.
Measured, not assumed:

**`vendor/imgui` is dead, not tangled.** 2.9 MB of source committed directly (not a submodule),
referenced by **zero** build files and **zero** source files. The only references that existed were
two stale comments — `rmlui_overlay.cpp:1` ("replaces the former Dear ImGui overlay") and
`docs/config.md`'s `UI` entry, which still described the overlay as "Dear ImGui … windowed only"
when both halves had been false for some time. Both are now gone, so there is nothing half-wired.

**psxport already has the developer stack, and it is better suited than ImGui here.**
`runtime/psx/debug/debug_commands.cpp` holds the developer verbs; `repl.cpp` (stdin) and `dbg_server.cpp`
(HTTP + `tools/dbgclient.py`) carry them and work with no window at all.

**And that is the deciding constraint.** `docs/workspace/PROTOCOL.md`: *agents never run windowed*. An ImGui
developer stack draws into the swapchain, so the primary consumer of developer tooling in this
project — an agent — could not see or drive any of it. That is precisely the defect this UI work
was sent to fix, and adopting a second stack now would double the amount of host UI that no
instrument can capture.

The sink pass (`RenderState::recordScreen`: the present image letterboxed, the overlay on top) draws the
window, and `pshot` runs the same pass into an off-screen image at the sink size, so host UI is
captured headless exactly as a player sees it.

If the "not yet" holds, the operator should remove the dead vendored copy rather than leave 2.9 MB
implying a stack that grep says does not exist (re-vendoring later is one `git clone`):

    git rm -r vendor/imgui

## A title's own menu

Every title draws its own overlay menu (plan 0237). The framework keeps what a row does; the title decides layout, grouping
and look.

1. Put `menu.rml`, its styles, fonts and pictures in the title's `assets/menu/`, each third-party font with its licence.
2. CMake: `psxport_add_menu_skin(<target> NAME <name> DIR <folder>)`, after psxport is added.
3. Return `&<name>_menu::skin` from `GameRuntime::menuSkin()`; include `<name>_menu_skin.h`.

The document has no `<tab-bar>`: its first `<pane>` is the root page and `open="<pane id>"` rows lead to the others.
`runtime/ui/menu_document.h` lists the rows, hosts and ids a document may author. Files are read by relative path, and
`../framework/<file>` reaches `assets/rml/` (`rml.rcss`). The packs' font (`ButtonPrompts.ttf`) and PromptFont are loaded for `<glyph>`.

- Group settings by what the player is looking for, at most about eight rows a page, with pages under pages. Show every
  setting, also those the game's own Options carries, so nothing is looked for in the wrong menu.
- Give each row a plain `help` line, shown in `#row_help` while the row has the focus.
- A title leaves a choice out while the player has not earned it through `GameRuntime::offersTitleSettingValue`; a row
  with nothing left to choose is hidden (Tomba! 2's abilities, each lent by a suit he has found).
- A setting or action no row shows is an error in the log at load ("the menu leaves out: ..."). `#title_settings` takes the
  title settings no row names; `#title_debug` and `#about` are filled from the title.
- Take fonts, colours, frames and cursor from the game's own menus. Draw new art after them, never game data, and share no
  look with another title.
- Lengths in `vh` keep the menu's share of the window the same at every size. The renderer has no `box-shadow`, `filter`,
  `opacity` or `backdrop-filter`; gradients, images, `ninepatch`, `border-radius` and font effects work.

Tomba! 2's `assets/menu/` is the worked example.

## Driving the menu without a window

A hidden window drives the menu through the player's own path: the control channel's `key`, `text`,
`mouse`, `touch` and `gamepad` verbs push SDL events into the window's queue on the main thread
(`input/input_injection.h`), and `HostInput` hands them to RmlUi exactly as a real device would. ESC on
a title screen opens the menu, a click at a tab's window coordinates selects it, arrows and Return walk and run rows. `pshot`
shows the result. `menu row <id>` opens the menu on a row and `menu choose <id>` also does what the row does, without a key. `menu` alone dumps every tab, pane and row with its LIVE value to the log.

The dump is the instrument that answers "did a change lose a row?" by measuring instead of by
counting two files by hand. It prints its counts first, so the enumeration always arrives with its
denominator.

An authored row is content, but it is not proof that a title implements the feature. Bindings ask
the title's `Mods` policy (`GameRuntime::interpolates()` for fps60) whether they are available. `MenuPane` removes an
unavailable binding from layout and navigation; it does not leave a disabled or inert row. Unknown
authored ids remain visible and loudly inert because those are document defects, not capability
absences.

## The one way out: Esc

Esc, the pad's menu button and the touch screen's do one thing at a time, the first of these that fits (`RmlOverlay::escape`, then
`psx::input::EscapeKey`, plan 0310):

| on screen | Esc |
|---|---|
| the bug report form, a row waiting for a key, a page of the port's menu | leaves it, one step |
| a native movie, or a scene the title says a button ends (`GameRuntime::skippable`, `skipButton`) | skips it |
| the game in play (`GameRuntime::escapeStep`: `Pause`) | the game's own pause; its OPTIONS row opens the port's menu |
| the game's pause or another menu of its own (`Back`) | back one step, by the game's own button |
| anything else (`PortMenu`, the default) | the port's menu |

The game's share is a press of its own button in the pad mask, before the recording, so a replay agrees. Where the game answers a
pause with nothing for 40 input turns, the port's menu opens instead.

While something can be skipped, Enter, Space and a controller's A, B and Start skip it too, whatever they are bound to, once they have
been up since it began. The corner names the key for the first four seconds (`RmlOverlay::showSkipPrompt`).

On a screen that takes Start alone, such as PRESS START, Confirm presses Start too (`GameRuntime::waitsForStart`).

B files a bug report over an open menu too: the menu stays under the form and is on the screenshot.

## Pads and button prompts

The menu takes PSX buttons from the keyboard and the pads through fixed bindings (`input/input_binding.h`), so no change
of the player's keys can lock them out of it:
Up/Down move between rows and Left/Right change tab; Cross runs a row and Circle closes. Cross flips a row of two
values (`RowBinding::values`). A choice or slider of more values, or a row of parts, takes Left/Right only while it
is edited: Cross starts editing it (marked `.editing`), then Cross cycles the selected part or leaves a value row,
and Circle, Up/Down or a tab change leave it. The pad's guide button, or L3 and R3 pressed
together where Guide never reaches the game (a launcher's virtual pad), does what ESC does, and Return and Space act as Cross. While it is open (`RmlOverlay::holdsInput`) `HostInput`
keeps the keyboard and the pads from the guest.

### Changing the keys

A menu document with an element `#key_bindings` gets the title's actions there (`ui/key_rows.*`): for each one a row of its keys and a
row of its controller buttons, then the touch screen's rows (arrange, put back) and the defaults. Picking a row makes it listen
(`KeyMap::listen`); the next key, mouse button, wheel turn, controller button or trigger is taken from the action that had it
and becomes this action's only one, on the keyboard and mouse or on the controller. Esc leaves it as it was. A title's own `menu.rml` has to carry the element.

A prompt is `<glyph button="cross"/>`: it names a PSX button. `psx::ui::MenuPrompts` draws it from
`psx::input::GlyphSet`, which `HostInput` keeps on the device the player last pressed: the bound key's
picture on the keyboard, the button in its family's art on a pad (Xbox, PlayStation or Nintendo,
from SDL's gamepad type, the face buttons labelled by SDL for that type). The pictures are Kenney's, Zacksly's or the outlined ones
(`psx::input::PromptArt`), and change only when the family or that choice does. Check it headless with
`gamepad make xbox` (or `playstation`), `gamepad guide tap` and `pshot`.

## Touch controls

`psx::input::TouchPad` (`input/touch_pad.*`) is the touch screen's controls, the shared touch-ui `Controls` with the buttons
the title declares (`GameRuntime::touchLayout`): a stick where the left thumb lands, the buttons at their corners, and a drag
beside them that turns the title's camera through `Pad::mouseLook()`. A title that declares none gets a PlayStation pad: d-pad, the four
face buttons, L1/L2/R1/R2, Select and Start. A gear opens the port's menu. The player moves and hides buttons by arranging them
(saved as `touch_places`) and sets their size and the drag's speed. `HostInput` owns it and hands it
every event first; a finger it claims reaches neither the overlay nor the game, and SDL makes no mouse
click of a touch (`SDL_HINT_TOUCH_MOUSE_EVENTS=0`). Its held buttons are ANDed into port 1 while the game
holds input. A gamepad button or a deliberate stick push hides it until the next touch.

It shows while the saved `touch_controls` setting (Display tab, `PSXPORT_TOUCH_CONTROLS`) is on and the
process has seen a touchscreen: from the start on Android, after the first finger on a desktop.
`RenderState::recordScreen` lays it out for the window's safe area and draws it after the RmlUi overlay
through `psx::ui::TouchPainter` (`ui/touch_painter.*`), touch-ui's painter over the RmlUi GPU renderer;
`pshot` includes it. Check it headless: `touch 1 tap <x> <y>` off the controls to show it, `touch 0 down`
on a button, `pshot`, and `PSXPORT_DEBUG=touch` logs each press with the port-1 mask.

## The bug report form

B opens the
shared `bug_report::Form` over the held frame; `psx::debug::BugReportSession` owns when and what
(see `docs/codemap.md`, "Bug report"). The form is a modal document in the menu context and is
recorded in the overlay's window pass, never into the present image, so the report's own screenshot
is the game's picture. Its pictures load through `RmlRenderInterfaceGpu::LoadTexture` (SDL_image,
premultiplied), which is why that method decodes files rather than refusing them.

RmlUi is the upstream 6.3 release as the `vendor/rmlui` submodule.

## Rules for adding to the menu

- **Text goes in through `psx::ui::set_text()` and nowhere else.** It is the only raw inner-RML call
  site in the subsystem; keep it the only one in the subsystem.
- **A new row kind is a new `RowBinding`**, not a branch in `MenuDocument`.
- **A new Mods-backed `toggle=`/`adjust=` id is a row in `mod_row_model.cpp`'s table.** Feature-owned
  state gets a cohesive control plus `RowBinding`, as `title_debug_rows` does;
  `MenuDocument` only maps the authored id to that binding. An unresolved id is an ERROR at load.
- **Non-ASCII glyphs in `.rml` are numeric character references** (`&#183;`), never HTML entity
  names: RML is XML-ish, and an unknown name renders literally. The test lints the shipped assets.
