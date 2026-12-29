# Configuration and logging

`runtime/psx/config/config.cpp` is the only owner of product configuration. Every knob is a CVar
private to its declaring file and read through a typed accessor: product and player settings in
`config_vars.h`, opt-in probes, dumps, watches and forced input in `diagnostic_config.h`. Code outside
`runtime/psx/config/` never names a CVar object and never reads the environment. A test or the runtime
command changes a knob by name with `set_runtime`/`clear_runtime`. No CPU-engine selector is a product
setting.

## Title launch settings

`launch_setting({keys...})` answers the disc paths a title identity names: the first key set in the
environment, otherwise the first key set in `./.env` (`KEY=value`, trimmed), otherwise empty. The disc
owner passes the title key before the shared `PSXPORT_DISC`. The keys a title asked for are reported as
`identity` by the environment audit, not as unknown. The memory card is title-neutral: `PSXPORT_CARD`
(`card_path()`) names it for every title, otherwise it is `card.mcr` in the title's user-data directory,
`Game::userDataDirectory` (`<user data>/<HostIdentity::userDataName>/`, the title's catalog slug when it declares none;
`$XDG_CONFIG_HOME`, else `~/.config`, on Linux), the folder its bug reports use, never a path in the checkout. Agent
and tool runs started through `agent_environment` set `PSXPORT_CARD` to `scratch/saves/card.mcr` of the working
directory when the caller names no card, so they never read or write the player's card. Before 2026-12-05 the card
was `<title root>/scratch/saves/card.mcr` (Mega Man X4 `megamanx4.mcr`, Toy Story 2 `toystory2.mcr` there); a player
copies that file to the new place to keep its saves. Until 2026-12-18 every title that declared no name shared
`<user data>/psxport/`; a title whose own card is missing starts from a copy of that shared card, with the
shared autosave copies whose save file names carry its serial (`CardAutosave::adoptEarlier`).

`PSXPORT_USER_DATA` (an absolute path, read once by `Config::fromEnvironment`) replaces the OS user-data root for
the whole process: each title's folder, the settings file's folder and a packaged run's working directory are then
named directories inside it. RecompLauncher sets it to its `{data}` folder through each title's
`recomplauncher.json`, so it can back up the cards, autosaves and settings. A title with no card there yet starts from
a copy of the player's card in the usual root (its own folder's, else the shared `psxport` one of before 2026-12-18) with
its autosave copies (`CardAutosave::adoptEarlier`); the originals stay as they are, and the two places do not follow each
other afterwards. Settings start at their defaults.

## Precedence

Declared variables resolve in this order, from lowest to highest precedence:

1. compiled default;
2. the user settings file;
3. a `PSXPORT_*` environment override;
4. a runtime control-channel override.

## The settings file

`load_settings`/`save_settings` (`config.cpp`) own the one file that holds the Value layer:

- `PSXPORT_SETTINGS` set: that file. `tools/port/launch_environment.py` `agent_environment` always sets
  it to a copy under the working directory's `scratch/settings/`, named by the tool's PID (seeded from
  the tool's tracked `.ini`, else empty), so a tool run never reads or writes the player's file or a
  tracked seed.
- unset, window shown: the player's `<user-data>/<executable stem>/settings.ini` from
  `lucent::platform::user_data_directory` (`~/.config/spyro_port/settings.ini` on Linux).
- unset, window hidden: no file; the run keeps its settings in memory and a save is refused.

The boot log names the file (`[cfg] settings: ...`). The file holds only knobs with a Value layer:
`lucent::cvar::save_file` skips a knob left at its default, and `Mods::save` sets the Value layer only
for a menu field that differs from the knob's live value, so an environment override the player left
alone is not written. A key the file already held stays in it.

Environment values are read only by the configuration owner and are never persisted. Runtime
overrides last for the process lifetime only. Invalid values and unknown names fail or are reported
at the configuration boundary; callers do not add local `getenv()` fallbacks.

## Typed launch config

`psx::config::Config` (`runtime/psx/config/typed_config.h`) is the immutable launch configuration.
`ProductHost` builds it once with `Config::fromEnvironment()`, which reads the process environment
through the CVar registry's `detail::env_*` surface, and every `Game` holds a copy as `game.config`. Titles and the
framework read these launch switches only there; they are not CVars and the runtime command cannot change them.

| field | variable | meaning |
|---|---|---|
| `unpaced` | `PSXPORT_NOPACE` | never sleep to hold the present rate |
| `repl` | `PSXPORT_REPL` | the stdin REPL drives the product loop, uncapped |
| `fps60` | `PSXPORT_FPS60` | this run's 60 fps choice; unset leaves the saved setting |
| `keys` | `PSXPORT_KEYS` | the player's changed keys and controller buttons, by action (`input/key_map.*`); empty is the title's layout |
| `touch_places` | `PSXPORT_TOUCH_PLACES` | touch buttons the player moved or hid |
| `PSXPORT_TOUCH_SIZE`, `PSXPORT_TOUCH_CAMERA_SPEED` | same | size of the touch buttons and speed of the camera drag, percent |
| `PSXPORT_SPEED_UP`, `PSXPORT_SPEED_UP_SWITCH` | same | how many times its speed the game runs at while sped up, 2 to 4; 1 makes the key an on and off switch |

Updates (`docs/updates.md`): `PSXPORT_UPDATE_CHECK` turns the daily check on or off for a run (the player's choice is the
settings file's `update_check=`), and `PSXPORT_UPDATE_API` names another release server for a trial.

A set variable resolves exactly as a `BoolVar`'s environment layer does (`lucent::config::flag`). A setting the player changes
at runtime is not config: 60 fps lives in `Mods::fps60` (`game.mods`), seeded from the settings file's
`fps60=` line and overridden for the run by `Config::fps60`, which is never saved. A shown window's run (the
player's) defaults to `aspect=3` (match the sink) and `fps60` on, so a player with no settings file gets the widened,
interpolated picture in the fullscreen window; a hidden run keeps 4:3 and fps60 off unless its settings name them. Checked 2026-12-15 on Tomba! 2: a hidden run with `aspect=1`, `fps60=0`, `ires=2` and `smooth_geometry=1` shows them in the menu, and a menu change rewrites the file with them and no fullscreen default. Native depth is `Mods::depth` (`PSXPORT_DEPTH`, default on; `presentation.md` Depth). Perspective textures are `Mods::perspective` (`PSXPORT_PERSPECTIVE`, default on); steady vertices `Mods::steadyVertices` (`PSXPORT_STEADY_VERTICES`, default on). These three are the port's choice, off only under the Vanilla preset: no menu row, never saved, and a line an older version saved is not read. `dev_menu=1` (`PSXPORT_DEV_MENU`) gives the menu its Debug page. Smooth geometry is `Mods::smoothGeometry` (`smooth_geometry=` line, `PSXPORT_SMOOTH_GEOMETRY`, default off) with its crease angle `Mods::smoothCrease` (`smooth_crease=` degrees, `PSXPORT_SMOOTH_CREASE`, default 65; `presentation.md` Smooth geometry). The title selector's
layout is also a settings-file value in `Mods`: `picker_selected_share` (the least fraction of
the width the selected panel takes, default 0.64; the other side takes the rest), `picker_slant` (seam slant as a fraction of
the width, 0.1) and `picker_width_response` (fraction of the remaining width travel per frame, 0.25).
`PickerSession` reads them from its host Game's `mods`. `last_title` is the title picked last, where the selector opens. The environment audit
counts `Config::environmentNames()` as declared.

The resolved value, source layer, and complete `PSXPORT_*` environment denominator are available
through `psx::config::report()` and the `cvars` runtime command. `PSXPORT_LOG_FILE` selects the log
sink; without it a shown window logs to the console and to `<state>/psxport/<executable>/last-run.log`
(`keepPlayerLog`). `PSXPORT_DEBUG` is the comma-separated diagnostic-channel set. `PSXPORT_OWNERS_DIR` (default `scratch/owners`,
empty disarms) is where the owner journal writes its JSONL at each screen change and at run end.

## The live debug endpoint

`PSXPORT_DEBUG_SERVER` names a loopback port for the live debug endpoint, an HTTP server (`POST /command`,
the body is one command line, the reply its text), where `1`
asks for the default port 5959 and a number asks for that port; unset, empty, `0` and anything that is
not a number in range leave it off. The text is interpreted once, by `debug_server_port()` in
`runtime/psx/debug/dbg_server.h`, and both of its readers use it: `DbgServer::start` binds the port, and
`debug_server_live()` tells a boot spine that a client will drive the run, which is why such a run is
not frame-capped.

The endpoint is a framework service, not a property of one boot spine. A title that owns its own frame
driver still has to call `DbgServer::start()` once, `DbgServer::honourPause()` before each frame, and
`DbgServer::service()` after it; the pause policy itself lives in the framework so the spines cannot
disagree about what a pause does. A title that omits those calls has no endpoint, and the symptom is a
connection refused against a product that is otherwise running normally.

`tools/dbgclient.py` is the client: a one-shot CLI, and `LiveClient` for a driver that sends many commands;
each command is its own request, so there is no connection to open or close.
Two commands exist so a running product can be QUERIED rather than read out of its log: `cvars` answers
the effective configuration with the layer each value came from, and `guest` answers the executor's own
denominators (calls, executed blocks and instructions, host dispatches, memory accesses, device clock
commits, invalidations by source, faults, and budget exits).

## Diagnostic runs

`PSXPORT_DIAGNOSTIC_RUN` accepts `product`, `compare-candidate`, or `compare-reference`. It labels
the role of the same interpreter/native runtime; it is not a CPU-engine selector. Consumer code reads
`psx::config::diagnostic_run_mode()` and harnesses use the typed, nestable
`psx::config::ScopedDiagnosticRun`. Both comparison roles suppress requested enhancements through
the shared `psx::config::enh()` / `enh_named()` gate so title code does not duplicate comparison
configuration semantics. Invalid roles fail closed at that gate and are logged by name.

The executor's shutdown and explicit turn-end reports print the same ledger lines `guest` answers:
`guest:` (calls, executed blocks and instructions, host dispatches, memory accesses, device clock commits
and the instructions they committed, invalidations, faults), `invalidations_by_source:` and `budget_exit:`.

## Logging

Runtime code logs through Lucent: `lucent::info`/`warn`/`error`, or `lucent::debug(channel, ...)` for a
diagnostic channel named in `PSXPORT_DEBUG`. A call site does not wrap a log call in its own
conditional. Expensive diagnostic work may be guarded by an interned `lucent::Channel` check, then
emits each complete line through the logger.

## Player settings

Player-facing settings are declared in `runtime/psx/config/config_vars.h` and exposed by the runtime UI.
Persistent settings use the platform user-data location supplied by the consuming title. The
checkout, current directory, and environment are not player-storage defaults.

A title adds its own stepped integer settings through `GameRuntime::titleIntSettings()`: a
`TitleIntSetting` names an `IntVar`, a label, a unit and a `psx::config::SteppedRange` (min, max, step;
`clamp` snaps to the nearest step, `stepped` moves one step and saturates, `cycled` wraps past the top). The settings
file stores the value under the CVar's name, `Mods::load` clamps it onto the grid, and the menu's Mods tab (absent
when the title declares none) shows one arrow-stepped row per setting. A setting with `labels` is a choice: the row
shows the label of the value's step instead of the number. Neighbouring settings that name the same `row` share one
row (`TitleSettingRow`, `forEachTitleSettingRow`): each is a part named by its `label`, lit while on; Left/Right choose
a part and pass to the tab bar at either end, Cross cycles it. `enh_int(var)` reads it, and reads 0 in a comparison
run. A setting marked `gameMenu` is shown by the title's own menus instead: the Mods tab leaves it out, and it is
still declared, clamped and saved like the rest.

### Presets

Vanilla, Modern and Reimagined (plan 0311) set every option they cover at once: `psx::game::Presets`, the first option of the
menu's root page and the page it opens (`runtime/ui/preset_rows.*`). The preset in use is worked out from the values and never
stored; values that fit none read Custom. A title has the row once it does two things:

1. `GameRuntime::offersPresets()` answers true. It is false by default, so a title that does nothing has no row.
2. Every one of its settings says what it is, in `TitleIntSetting::preset` (`runtime/psx/game/preset_values.h`). A title that
   takes part with a setting that says nothing stops at start with its name in the log.

| `.preset =` | for |
|---|---|
| `presetModern(vanilla, modern)` | the artists' own work shown better, or the game easier to handle |
| `presetReimagined(off, on)` | what the artists did not make |
| `presetChosen(off)` | a mod that changes how the game plays, an added pack: Vanilla turns it off, the others leave it |
| `presetLeftAlone()` | keys, volumes, language, the game's own options |

Reimagined is shown only where it turns something on. The Mods rows say theirs in `ModRowModel`'s table. Vanilla also draws 3D as
the console did (`Mods::drawAsConsole`: slot order, affine textures, whole-pixel vertices, the game's bitmap letters), because
those have no option of their own.

## Render path

`PSXPORT_RENDER_PATH` is `record` (default) or `device` (`render_path()` in `config_vars.h`). `Game`'s
constructor installs it on its Core; any other value warns and stays on `record`. `docs/presentation.md`
says what each path presents.

## Verification

A run that asked for a wide picture and did not get one is told so, by name and by reason, in the
`[wide]` announcement: `classifyWide()` in `runtime/psx/present/picture_announce.h` decides between
widened, not requested, no title projection, the `device` path, `ASPECT_AUTO` on a sink that is not
wide, and a request that was possible and still did not grow the width. A refused outcome is a
warning. The announced `render_width` is derived with the presenter's own `present_display_width`.

## PSXPORT_OVERRIDE_DIFF — does this native override equal its original?

`PSXPORT_OVERRIDE_DIFF` arms the per-function override differential (`runtime/cpu/override_differential.h`)
for a comma- or space-separated list of **registered override names** or **`0x`-prefixed guest entry
addresses**. Empty (the default) disarms. For each selected override it shadows the first
`PSXPORT_OVERRIDE_DIFF_FIRST` calls (default 16) and every `PSXPORT_OVERRIDE_DIFF_EVERY`th call after
that (default 64; 0 = none): the original runs live, the native runs against the restored entry state
with the original's device traffic replayed to it, the two post-states are compared under the MIPS O32
contract, and the run continues from the **original's** state. An override registered with
`NativeReturn::Void` (the guest function returns nothing) is not judged on v0/v1. `PSXPORT_OVERRIDE_DIFF_DEAD_STACK`
(default 8192) bounds the callee-frame window below the entry `sp` whose differences are counted but not
judged. The log line of a mismatch lists up to eight further differences after the first. `PSXPORT_OVERRIDE_DIFF_REPORT` (default `scratch/override_differential.json`, cwd-relative) is the
JSON report, read by hand after the run. An unparsable list is refused by name and arms nothing, so
no report is written. What is and is not compared is written into the report itself (`compared`,
`not_observed`).

## PSXPORT_STORE_OBSERVE — which instruction wrote this guest word

`PSXPORT_STORE_OBSERVE` is a comma- or space-separated list of hex **guest addresses of store
instructions**, up to `kMaxObservedStoreTargets` of them, e.g. `0x80083884,0x8007DB3C`. Empty is the
default and disarms, so an ordinary run pays one string compare and nothing per instruction. It arms the
executor's store observer, which names the **guest** PC of an executed store together with the full
register file. It observes exactly the armed store PCs.

**THESE ARE STORE PCs, NOT DATA ADDRESSES — and that is the whole usability question.**
`GuestExecutor` matches each armed target against the pc of the executed STORE. So the instrument answers
"what does this store instruction write, and with what registers", NOT
"which instruction wrote this word". Arming a data address matches nothing and the resulting zero is not
evidence. Measured 2026-09-27 on Spyro 1: arming the two store PCs `0x8007DB3C` and `0x8007DB54` produced
**24,332 correctly attributed callback lines** with both positive controls firing, while arming the data
address `0x80078AE0` matched none of 9,366,306 executed instructions on a word that
demonstrably changes every frame. The per-target report row echoes the armed value in a column that
reads like an address, which is exactly what makes the mistake easy. **To find which instruction wrote a
word you must already know the instruction**: use `PSXPORT_CW` for host-reaching stores, or read the
store out of the listing. An earlier version of this section claimed the surface named "the instruction
that wrote this word", and that claim was wrong in the way that matters — it invited arming a data
address and reading the silence as a result.

`PSXPORT_CW` sees every store to RAM or the scratchpad, native or guest: the executor sends each guest
store through `Core::writeGuestMemory`, including stores to a constant address. `PSXPORT_STORE_OBSERVE` is armed by
`TitleSession::boot` beside the live endpoint.

Two honest limits, both stated in `runtime/cpu/store_observe.cpp` rather than papered over:

- `StoreObservation` does **not** carry the address that was written. With several addresses armed, run
  them one at a time, or read `store_observe_report`, whose per-target rows do carry each address's
  store counts and the guest PC of its last one. The callback line therefore does not invent a target.
- An unarmed observer reports **nothing**, so its silence is not evidence. `store_observe_report` prints
  the executor's own executed instruction count (`instructions=`) beside the per-target counts, and
  the arming lines print how many addresses were accepted — so "ran and matched nothing" is
  distinguishable from "never ran". An unparsable or over-long list is REFUSED with the offending token
  named, rather than silently watching a prefix, which is the failure this area has already produced
  once.

A title wanting richer handling than a log line calls
`GuestExecutor::configureStoreObserver` itself with its own callback; this is the
configuration-driven path, so an investigation needs no product edit.
