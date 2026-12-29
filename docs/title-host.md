# Title host

The framework's multi-title product host: one process, one window and one presentation device, an
in-window title selector, the chosen title, and back to the selector. A port with several titles
(Spyro 1/2/3, Crash 1/2/3, Spider-Man 1/2, Tomba 1/2) supplies a catalog and a factory for it; the
framework's one `main` runs it through `psx::host::ProductHost`. A title writes no `main`, command line or
selector code of its own. Code lives in `runtime/psx/host/` (private to the framework) and, for the
catalog contract a title implements (`title_catalog.h`, `single_title_catalog`, `title_selection`,
`title_availability`), in the public `runtime/psx/catalog/`; namespace `psx::host`.

## What it owns

| File | Owner |
| --- | --- |
| `title_catalog.h` | `TitleIdentity` (one title: serial plus file identity, and its disc facts) and `TitleCatalog` (what a product supplies, including its provisioning root) |
| `first_run_page.h` | `FirstRunPage`: a product's look of the first-run screen, named by every `TitleIdentity` of its catalog |
| `single_title_catalog.{h,cpp}` | `SingleTitleCatalog`: the catalog of a one-title product, built from the title's identity, its provisioning root and its runtime |
| `title_selection.{h,cpp}` | `selectExecutable`, `selectExecutableFile`: does these bytes match this catalog entry (size, PS-X EXE header words, SHA-256); the file variant returns the bytes it authenticated |
| `title_availability.{h,cpp}` | `TitleAvailabilityProbe`: which catalog titles are provisioned and authenticate at `<root>/<slug>/<serial>` right now |
| `executable_provisioner.{h,cpp}` | `provisionExecutable`: a missing `<root>/<slug>/<serial>` extracted from the title's own disc, authenticated before it is written |
| `title_disc.{h,cpp}` | `TitleDisc`: a title's disc for one read, keyed (`discEnvVar`, `PSXPORT_DISC`, the saved choice) or one exact image |
| `saved_disc.{h,cpp}` | `SavedDisc`: the disc image the player chose at first run, `<user data>/<slug>/disc-path`, and `bind` that points a `DiscState` at the title's key and then at it |
| `title_user_file.{h,cpp}` | `TitleUserFile`: one file in a title's user-data directory and its whole-file replace (written to `<file>.pending`, renamed over); `SavedDisc` keeps its file through it |
| `first_run_setup.{h,cpp}` | `FirstRunSetup`: the shared setup-ui screen that asks for the disc (`judge` is its validator), saved through `SavedDisc` |
| `title_session.{h,cpp}` | `TitleSession`: one boot-to-exit run of one title as a steppable owner; destruction is the whole teardown |
| `session_run.h` (`runtime/psx/game/`) | `SessionRun`, held per `Game` as `Game::run`: a title's request to end its run |
| `run_budget.{h,cpp}` | `RunBudget`: the process's run cap in presentation-fence steps, decided once from `PSXPORT_NATIVE_FRAMES` |
| `picker_session.{h,cpp}` | `PickerSession`: the selector frame loop: input, the layout, the panes, the pick |
| `picker_runtime.{h,cpp}` | `PickerRuntime`: the selector's own `GameRuntime`; the control commands `picker`, `pick`, `select` |
| `picker_content.{h,cpp}` | `PickerContent`: the available titles and the panel-to-title mapping |
| `picker_layout.{h,cpp}` | `PickerLayout`: panel geometry, seams, the width animation, the pick's slide and the selected panel's clear width |
| `picker_panes.{h,cpp}` | `PickerPanes`: the panes one selector frame draws: each panel's tile, its art, the dividers |
| `panel_art.{h,cpp}` | `PanelArt`: a title's art read from its disc (`GameRuntime::panelArt`, drawn by `present/art_scene`) and its lazily uploaded texture |
| `picker_panels.{h,cpp}` | `PickerPanels`: every panel's picture, and the title screens that run in those that are scenes |
| `product_host.{h,cpp}` | `ProductHost`: the process top level; owns the command line and help, the window and device, the `QuitScope`, the `RunBudget` and the process watchdog |
| `product_main.cpp` | The framework's only `main`: builds the title's catalog and calls `ProductHost::run`; compiled into each product by `psxport_add_product` |

## The catalog contract

```cpp
class TitleCatalog {
  virtual std::string_view productName() const = 0;          // the window title, picker heading and help name
  virtual std::filesystem::path provisioningRoot() const = 0; // where <slug>/<serial> is provisioned
  virtual std::span<const TitleIdentity> titles() const = 0; // index i is catalog entry i everywhere
  virtual GameRuntime &runtime(std::size_t index) const = 0; // installed before that title's Game exists
};
```

`productName()` is the window title for every catalog, one title or several; `ProductHost` sets it on
the presentation before the first present, and no `Game` names the window.

`TitleIdentity` also carries the title's disc facts: `discEnvVar` (the environment/`.env` key read
before `PSXPORT_DISC`), `discExecutablePath` (the boot executable's ISO9660 path, `/`-separated) and
`defaultExecutable(root)` (`<root>/<slug>/<serial>`, the one spelling of where a provisioned executable
lives, used by the probe, the size-1 catalog and the help text).

A selection means serial plus file identity, never the label. `TitleIdentity::slug` is the directory
under `provisioningRoot()` (relative to the working directory: `scratch/assets` or `scratch/bin`), and `pick <slug>` on the control channel resolves against it. The
catalog and the `TitleIdentity` storage must outlive the host; `TitleAvailability::index` is the
catalog position handed back to `runtime(index)`.

## Provisioning, boot entry and admission

Before `ProductHost` selects anything it calls `provisionExecutable` for each catalog title whose
`defaultExecutable` is missing (the one title of a size-1 catalog, every title before the selector's
first probe). It opens the title's disc on its own `DiscState` keyed by `discEnvVar`, reads
`discExecutablePath`, authenticates the bytes with `selectExecutable` against that title alone, and
writes them only on a match. A present file is never read or rewritten. Only `ProductHost` calls it.

The disc is resolved in one order everywhere (`runtime/psx/cd/disc.cpp`): the title's key, `PSXPORT_DISC`
(environment, then `./.env`), the player's saved first-run choice, a `*.chd`, `*.cue` or `*.bin` drop-in. `SavedDisc::bind`
sets the first and third on a `DiscState`; `TitleSession::boot` and `TitleDisc` both use it.

With no argument a one-title product provisions its executable. If it is neither there nor extractable, `FirstRunSetup` shows the shared setup-ui screen (one judged image, adopted, not
copied): the chosen image must open as a CHD, cue sheet or raw .bin and its `discExecutablePath` must authenticate as the
title; an accepted path is saved and provisioning runs again. The image is chosen in the system's own file window, or, where there is none, in a list on that screen (plan 0297). Closing the screen exits 0. With the
window not shown (`psx::config::show_window()` false) it renders one offscreen frame, logs the key to set and
exits 2, so a test run never waits on a player. With the debug channel `setup` that frame is
`scratch/screenshots/first_run.png`. A selector with no available title shows each title's
first-run screen in turn and opens when one was provided; with none it exits 0.

A product dresses that screen with `assets/first_run`: `page.json` (`accent`, and `align`, the part of the picture an upright
screen keeps), `picture.png` and `emblem.png`. `tools/port/first_run_art.py` draws both pictures, the first from
`packaging/linux/first-run-picture.svg` and the emblem from the title's icon; `psxport_add_first_run_page(<product> DIR
assets/first_run)` compiles them in, and the title sets `.firstRunPage = &psx::host::productFirstRunPage`. Nothing on it
comes from a game.

A packaged run (`Config::package`: the AppImage's absolute `APPDIR` with assets under `usr/share/psxport`, a
macOS `.app`, or a Windows executable with `assets/` beside it) applies `psx::config::applyPackagedDefaults` (a
shown window and those assets) and enters
`<user data>/<executable name>`, the settings directory, so the provisioning root is user data for a
one-title product and the selector alike. The memory card is user data in every run, packaged or not:
`<user data>/<userDataName>/card.mcr` (`Game::userDataDirectory`, `config.md`).

`GameRuntime::startProgram` enters the guest, called by `TitleSession::boot` after the overrides,
the control channel and the display clear. Its default does nothing: the title's frame driver enters
at the executable's entry. A crt0 title runs `psx::game::Crt0Boot` (`runtime/psx/game/crt0_boot.h`)
with its measured `Crt0Image`; an incomplete group is refused by name
(`1 of 8 crt0 field(s) are unset (libcInitEntry)`) and the process exits 1 before any guest write.
Tomba 2 replays crt0; its MAIN.EXE handoff follows in its `startProgram`. CTR, Tekken 3, Vagrant
Story, Spider-Man 2 and C-12 keep the default.

`GameRuntime::admitExecutable(core, bytes)` maps the executable and sets the entry registers. Its default is `loadPsxExeImage` plus `applyPsxExeTopLevelRegisters`; a title that publishes
its own image identity overrides it (Crash Bash, which publishes its resident code range and sets no
top-level registers; Vagrant Story, which checks its header and registers its native leaves against the
published resident generation). A refusal leaves Core unchanged and refuses the boot. The bytes reaching it are
the ones the host authenticated against the catalog: `selectExecutableFile` (`runExecutable`) or the
probe (the selector) returns them, `TitleAvailability::bytes` carries them into the session, and the
file is read once. No title authenticates them again.

Every boot goes through `TitleSession::boot`; the framework has no other boot spine. Crash Bash, Toy
Story 2, Mega Man X4, CTR, Tekken 3, Vagrant Story and C-12 are one-title catalogs (`SingleTitleCatalog`): no argument provisions and boots their one executable,
and a title's own run-end lines come from `reportRun`.

`GameRuntime` carries two optional virtuals the host asks, each with a neutral default:

- `panelArt(Disc &)`: the title's selector art read from its own disc, as an `ArtScene`
  (`runtime/psx/present/art_scene.h`): VRAM uploads, the raw-texture sprites its title screen draws them with, and the
  triangles of its models. `drawArt` draws it on the CPU over a cleared or black canvas, at the canvas's own pixels or,
  for models, at the height the scene names. `nullopt` by default, so the panel is a plain tile.
- `reportRun(Core &)`: title-specific lines after the framework's `run complete` line.

## Data flow

`ProductHost::run(argc, argv)` owns the command line. `-h`/`--help` prints the usage from
`productName()`, the provisioning root and the catalog's titles, and boots nothing. An
argument named like one of the catalog's serials runs that executable (`runExecutable`); any other argument is a disc
image, and the title whose executable it holds runs from it (`runDisc`), whatever disc is configured. No argument runs the selector, except
for a catalog of one title, which boots `<root>/<slug>/<serial>` directly. Anything else is refused with
exit status 2, as is an executable that does not authenticate.

`ProductHost::runSelector` probes the catalog, builds `PickerContent`, reads each available title's art from its
disc once (`PanelArt::read` through `TitleDisc`), and runs `PickerSession`. On a choice it creates a `TitleSession`
for the title; `runToEnd` boots it, claims the debug endpoint, and steps it until `TitleSession::end()`.
`session return` or the ESC row ends it as `ReturnedToSelector` and the selector runs again on the same title.
`runExecutable` skips the selector and runs one serial-identified executable.
`--title <name>` (a title's slug, `tomba2`, or its serial, `SCUS_944.54`) plays that title at once and shows the selector
only when the player returns to it: for a launcher that lists each title of a collection. A title with no disc yet asks for
its own disc first; an unknown name is refused with exit status 2.

A title may have several revisions (`TitleIdentity::revision`): entries next to each other with one slug, serial and disc key. The
player sees one title; the host takes the revision whose executable is on the disc (`revisionOnDisc`).

### The selector

Each title is a picture from its own disc; one whose title screen is a scene runs that screen in its panel.

- **Every title has a panel.** The available titles stand side by side across the window, split by slanted
  seams (`PickerLayout`); three titles are three panels. The selected panel's share of the width is at
  least the settings file's `picker_selected_share` (default 0.64), and grows until a full picture's sides fit, leaving
  every other panel a fifth of the width (`PickerLayout::widenSelectedTo`); the others share the rest. The selector opens
  on the title picked last (`last_title` in the settings file). Left and right (or `select left|right`,
  `select <slug>`) move the selection round the ring and the seams ease to the new widths.
- **The picture.** Each title gives what suits it (plan 0253), shown by `PanelArt`, centred on the panel and cut by
  its seams; a title with nothing is a plain tile. Selection changes widths and colour, never a picture's scale; the
  selected panel is in colour, the others pure greyscale.
  - *Art from the disc* (`GameRuntime::panelArt`), at a whole texel scale: a full picture (no transparent pixel)
    covers the panel, at the smallest scale at which every full picture covers a selected panel; a wordmark is shown
    whole on the tile, at the largest scale at which every wordmark fits the window's height and the selected panel's
    clear width. Art drawn at a height of its own (`ArtScene::lines`), or with pixels that are not square, covers the
    panel at any scale, as a scene does. Each title's art is read on a thread of its own before the selector's first frame.
  - *A scene* (`GameRuntime::panelScene`, `panelSceneShowing`) for a title whose title screen is not a painting: that
    screen, running, covers the panel at any scale in place of the art once it is up.
- **The scene.** `PickerPanels` starts each such title behind its art while the panels stand still and runs it from
  power-on, for a few milliseconds of every selector frame: unpaced, unheard and with nothing composed
  (`Game::reachingScene`). The title takes the shortest way it has (`panelSceneButtons`, and hooks of its own), ending
  its logos and holds as a press would. The selected panel's scene comes first. Each goes on, still
  unpaced, to where it makes a good still (`PanelScene::settleMs`: a logo has landed, a camera has stopped), and is
  shown from there, so it takes over from its kept picture without a jump. That still is kept in `<user data>/<slug>/panel-scene.png`, at most 1080 lines high, and stands in the panel from
  the selector's first frame the next time, until the scene itself is there. The first time there is no still: a title with art shows
  that until its scene is there. While none of the panels has a scene's picture the scenes get most of every second
  field, and those of titles without art are shown all together.
  A selected scene that is up paces itself, and
  each of its presents draws the selector around it; it takes no player input, has the speakers, and keeps an empty card
  in `<user data>/<slug>/panel-card.mcr`. Another panel's scene waits where it was. Left alone, the title goes on into
  its own attract demo. It draws no "press start" (`Game::nobodyPlays`). A pick ends every scene and boots the title from
  the start.
- **Missing discs.** A title whose disc does not open has no panel, even with its executable extracted before; the
  band names the titles left out (`PickerContent::missingNotice`).
- **The band.** A dark band along the bottom (`assets/rml/stage.rml`, `psx::ui::StageBand`, drawn by the
  selector Game's `RmlOverlay` like the menu, under it) lists every title, the selected one bright, and the
  hint line in the glyphs of the device last pressed (`MenuPrompts`). It is sized in `vh`, from the window.
- **Pick.** Cross or Start (or `pick <slug>`) hides the band and slides the seams out until the picked panel
  covers the window (`PickerLayout::pick`); then the selector's Game is destroyed and the title boots. The window
  and GPU device are `ProductHost`'s and outlive every session.

The selector is the host Game's screen: it builds through `DisplayPresenter::buildPanes` and shows through the
same present, overlay and RmlUi menu as a title frame, so ESC opens the menu over it. The selector's Game holds
the control channel until the title claims it.

`ProductHost` hands every session its `SessionServices`: the presentation device, the process
`QuitScope`, the `RunBudget` and whether `PSXPORT_LOAD_STATE` is still owed (only the process's first
product session loads it; a title picked after a return boots from power-on). A session knows only whether a selector is there to return to.

`TitleSession::boot`, in order: refuse a boot entry the image cannot honour; read the executable;
install the title's runtime and build its `Game`; attach the
`QuitScope` to its `HostInput`;
the disc key from the title's `TitleIdentity`; `GameRuntime::admitExecutable`; the configuration audit
(`psx::config::report_once`); the per-Core device binds (each device powers on at its first bind, then the
pad and memory card, then the `a0`/`a1` seed); `GameRuntime::registerOverrides` then `FrameLoopShell::prepareProduct`;
`DbgServer::start` and `store_observe_attach`; a `DisplayPresenter` transition present;
`GameRuntime::startProgram`; for the first product session only,
`psx::state::applyConfiguredState` (fatal on failure); then the present-to-present series restarts, so the boot's gap
is not counted as a missed present.

`TitleSession::step` ends the session before stepping on, in order: `session return`
(`ReturnedToSelector`), `Game::run.requestEnd()` (`TitleEnded`), a window close or
client `quit` (`Quit`) or an exhausted `RunBudget` (`BudgetSpent`). With `PSXPORT_REPL` it then
waits in `Repl::beforeStep` for a `run N` that covers the step (`quit`, `end` or EOF is `Quit`).
The body is `FieldTurn::beginField`, `FrameLoopShell::step` (one presentation fence; the field number a
`FrameDriver` receives counts from 1 and goes up by one per step),
`RunBudget::step`, `Repl::afterStep`, `FieldTurn::endField`.
A booted session's destructor prints the one `RunEndReport` (`run complete`, the executor
ledger, guest-call census, present intervals, record stability, audio queue, `reportRun`). `Quit` and
`BudgetSpent` end the process; `ReturnedToSelector` and `TitleEnded` go back to the selector when
the run came from it, and end the process under `runExecutable`.

### RunBudget

`RunBudget` bounds a whole run, counted in presentation-fence steps: one per product step and one per
selector frame. An explicit `PSXPORT_NATIVE_FRAMES` wins; otherwise a pad replay or resume, the REPL or
a live control client leaves it uncapped, a shown window is uncapped and a hidden one stops at 120.
This is the only place the live-client rule lives: `DbgServer::start` opens the channel and answers
no cap, and `ProductHost` takes the process's cap from `RunBudget::fromConfig`.

### Process lifetime

Once `run` has a selector or a title to start, `ProductHost` builds its process state: the window
and device, the `QuitScope`, the `RunBudget`, the watchdog and the host diagnostics
(`memcensus_init` and `psx::config::report_once`: the memory census and the active-config report). Help and refused
arguments build none of it. The watchdog is disabled when the host is destroyed; sessions never arm
or disarm either. A window close is recorded on the `QuitScope` instead of exiting in
the event drain, so it reaches the run-end report like a client `quit`.

## Invariants

- The window and its device are the product's and outlive every session.
- Fullscreen is the player's saved choice (`fullscreen` in the settings file, default on; `PSXPORT_FULLSCREEN`
  overrides one run): the Display menu's Fullscreen row, F11 or Alt+Enter flip it, and `RenderWindow::followFullscreen` applies a
  change after each present's event drain.
- A handheld's built-in controller reaches SDL without Steam: InputPlumber (Bazzite, SteamOS-likes) hides the
  device and offers a Steam Deck protocol HID target under a per-device Valve product id (0x12F0, 0x12FA-0x12FF),
  which the SDL fork treats as a Steam Deck controller; stock SDL sees no pad there until Steam runs.
- A Core snapshots the installed `GameRuntime` when it is constructed, so `TitleSession::boot`
  installs `catalog.runtime(index)` immediately before building its `Game`.
- While the selector is up, the only guests that run are the panels' own title scenes, and every one ends before the picked
  game boots.
- Nothing under `runtime/psx/host/` names a title, a serial or a slug.

## Adopting it

1. Implement `TitleCatalog` with the title identities (measured from the executables) and one
   `GameRuntime` per title.
2. Override `panelArt` where the decomp records where the title's art lives on its disc.
3. Declare `std::unique_ptr<psx::host::TitleCatalog> createCatalog();` in the catalog header and build
   the product with `psxport_add_product(<target> CATALOG <ns>::createCatalog HEADER <header>
   [SOURCES ...] [LIBRARIES ...])` (`cmake/psxport.cmake`). The title writes no `main`.
4. Have the title's frame drivers call `core.game->run.requestEnd()` when the title cannot go on; a
   picked title then returns to the selector.

## Running

`PSXPORT_DEBUG=picker` logs the selector's choices; each title's art logs `<title> panel art WxH from its disc` once.
The headless walk (`picker`, `select left|right`, `tap left|right`, `pshot <path>` for the
selector's frame, `key`/`mouse`/`gamepad` input, `pick <slug>`, `session return`, `pick <slug>`) runs on a built port with `PSXPORT_DEBUG_SERVER` and
`tools/dbgclient.py`; see the consuming port's docs for its route.
