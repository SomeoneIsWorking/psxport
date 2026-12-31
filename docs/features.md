# Features — psxport

Each feature is a chain of hops from the product loop to the code that does the work. A hop row names
its owner as `path:Symbol` (paths under `runtime/`). A title joins a hop as `psxport F-X.n` in its own
`docs/features.md`; the **title** column names the `psx::game::GameRuntime` virtual or capability the
title answers there. A hop with no title entry runs on the framework alone.

## F-BOOT — from launch to the title's first instruction

| hop | owner | title |
|---|---|---|
| 1 | `psx/catalog/title_catalog.h:TitleCatalog`, `psx/host/title_disc.cpp:TitleDisc` — the titles a product offers and the disc each reads (`discEnvVar`, `PSXPORT_DISC`, saved choice) | `createCatalog`, `TitleIdentity` |
| 2 | `psx/host/executable_provisioner.cpp:provisionExecutable`, `psx/catalog/title_selection.cpp:selectDiscExecutable` — the authenticated PS-X EXE from the disc | |
| 3 | `psx/host/product_host.cpp:ProductHost::run` — one `Game` per picked title on the shared window | |
| 4 | `psx/host/title_session.cpp:TitleSession::boot` → `GameRuntime::admitExecutable` — the EXE header and resident image | `admitExecutable` |
| 5 | `TitleSession::boot` → `GameRuntime::startProgram`; `psx/game/crt0_boot.h:Crt0Boot::run` for crt0 replay | `startProgram` |
| 6 | `TitleSession::boot` → `GameRuntime::registerOverrides`; `psx/game/game.cpp:Game::wireRuntimeMembers` → `createSession`, `createFrameDriver` | `registerOverrides`, `createSession` |

## F-TURN — one logic frame

| hop | owner | title |
|---|---|---|
| 1 | `psx/host/title_session.cpp:TitleSession::step` → `psx/frame/frame_loop_shell.cpp:FrameLoopShell::step` | |
| 2 | `FrameDriver::stepFrame` — one guest turn and exactly one `FramePresenter::commit` | `createFrameDriver` |
| 3 | `psx/platform/coro.h:Coro` — the continuation a title's own task scheduler runs on, stepped by its frame driver | session member |
| 4 | `psx/boot/run_end_report.cpp:RunEndReport::emit` → `GameRuntime::reportRun` | `reportRun` |
| 5 | `psx/frame/frame_presenter.cpp:FramePresenter::commit` → `GameRuntime::presentDeadline` (default `psx/frame/frame_pacer.cpp:FramePacer::subframeDeadline`) → `psx/present/display_presenter.cpp:DisplayPresenter::showAt` | `presentDeadline` |

## F-INPUT — host pad to guest

| hop | owner | title |
|---|---|---|
| 1 | `psx/input/pad_input.cpp:Pad::serviceFrame` → `GameRuntime::deliverPad`; default BIOS pad path, `psx/input/stock_pad_buffers.cpp:StockPadBuffers` for buffer-writing titles; a title whose `GameRuntime::padPorts` is 2 or 4 gets each further player from the next physical controller or the control channel's `p2` to `p4` words (live input only; `.pad` record and replay serve port 1) | `deliverPad`, `padPorts` |
| 2 | `psx/input/pad_input.cpp:Pad::currentPhase` → `GameRuntime::inputPhase` — the phase a `.pad` replay matches on | `inputPhase` |
| 3 | `psx/input/pad_record_replay.cpp:PadRecordReplay` — `.pad` record and replay; host input (keyboard, gamepads and the control channel's virtual gamepad), force/hold, host suppression and replay each win over the one before | |
| 4 | `psx/input/host_input.cpp:HostInput` — the one SDL drain: key state, the overlay, a window close on the `QuitScope`; no window means no host buttons | |
| 5 | `psx/input/sio_pad.cpp` — the controller port's DualShock: answers digital while the title does (`GameRuntime::padAnswer`), else digital at power-up, switched to analog by the guest's own configuration commands (0x43/0x44, libpad's PadSetMainMode); `Pad::analog` follows it or `GameRuntime::analogPad`, and an analog pad sends ID 0x73 and the sticks (`pad_delivery.h:PadPacket`) while the left stick stops pressing the d-pad, and the right stick reaches the guest centred while `GameRuntime::hostOwnsRightStick` (a title camera reading `Pad::cameraStick`, whose inversion settings and sign `psx/input/camera_stick.*` owns, plan 0271); `.pad` v2 records the sticks (`'A'` runs); Crash Bash and CTR switch it to analog themselves (PadSetMainMode) and read `gamepad axis leftx` (checked 2026-12-15: Crash Bash `Pads[0]` lx 0xFE/0x00/0x7F, CTR gamepad[0] stick 0xFF/0x00/0x80, type 2) | `analogPad` |
| 6 | `psx/input/host_input.cpp:HostInput::followMouseLook` → `Pad::mouseLook` — the mouse as the camera's look: the shown, focused window holds the mouse while the title's pad frames are served; settings and whole angle steps in `psx/input/mouse_look.*` (plan 0241) | `mouseLook`, `Pad::mouseLook()` |
| 7 | `psx/input/key_map.cpp:KeyMap` — which button or title action each key, mouse button and controller button does: the title's layout with the player's changes; `Pad::actionDown` reads an action with no PSX button | `keyLayout` |
| 8 | `psx/input/touch_pad.cpp:TouchPad` — the touch screen's buttons, the title's or a PSX pad; its camera drag joins `Pad::mouseLook` | `touchLayout` |

## F-PICK — the in-window title picker

| hop | owner | title |
|---|---|---|
| 1 | `psx/host/panel_art.cpp:PanelArt::read` → `GameRuntime::panelArt` through `TitleDisc`, drawn by `psx/present/art_scene.cpp:drawArt`; `PickerPanes::build` draws it at the shared scale | `panelArt` |
| 2 | `psx/host/picker_session.cpp:PickerSession::run` — input, layout, panes, the pick; `psx/host/product_host.cpp:ProductHost::runSelector` boots the picked title's `TitleSession` and runs the selector again on its return; `psx/host/picker_runtime.h:PickerRuntime`; one window | |

## F-RENDER — guest GPU work to the screen

| hop | owner | title |
|---|---|---|
| 1 | `psx/present/render_mode.h:RenderMode`, `psx/config/config_vars.h:render_path` — `record` (default) or `device`, installed by `Game::wireRuntimeMembers` | |
| 2 | `psx/debug/ot_attr.cpp:OtAttr::refreshPool` → `GameRuntime::packetPool` — the packet pool `otattr` attributes | `packetPool` |
| 3 | `psx/present/display_presenter.cpp:DisplayPresenter::presentedRect` → `GameRuntime::visibleLines` | `visibleLines` |
| 4 | `psx/render/render_present.cpp:RenderState::presentInputs` → `GameRuntime::guestPictureIsNativeWidth` | `guestPictureIsNativeWidth` |
| 5 | `psx/gpu/gp0_record_tap.h:Gp0RecordTap`, `psx/present/frame_record.h:FrameRecord` — the device's GP0 work recorded per logic frame | |
| 6 | `psx/present/display_presenter.cpp:DisplayPresenter::build` — the shown record, rasterised; `show` presents it | |

## F-WIDE — widescreen

| hop | owner | title |
|---|---|---|
| 1 | `psx/present/guest_widescreen_projection.cpp:requestedAspect` → `GameRuntime::guestWidescreenProjection` — the canvas aspect and margins | `guestWidescreenProjection` |
| 2 | `psx/present/guest_widescreen_projection.h:GuestProjectionPlan` — the margin a title widens its own guest culls by | title render code |

## F-FPS60 — 60 fps from a replayed draw

| hop | owner | title |
|---|---|---|
| 1 | `psx/frame/frame_presenter.cpp:FramePresenter::presentRecords` → `GameRuntime::replayFrame` — the title's draw section replayed for each in-between (`present/replay_frame.h:ReplayFrame::at`) | `replayFrame` |
| 2 | `psx/frame/frame_presenter.cpp:FramePresenter::commitSealed` → `GameRuntime::sealedFrameIsCut` — no in-between across a cut | `sealedFrameIsCut` |
| 4 | `psx/game/game.cpp:Game::wireRuntimeMembers` → `GameRuntime::interpolates`; `psx/debug/mods.h:Mods::fps60` | `interpolates` |

## F-FMV — movies

| hop | owner | title |
|---|---|---|
| 1 | `psx/movie/native_fmv.cpp:Fmv::play` — a movie a title starts, decoded and presented until it ends | title movie owner |
| 2 | `psx/movie/fmv_decode.cpp` — STR frame assembly and BS decode through `psx/movie/mdec_device.cpp:MdecDevice`, XA through `psx/audio/xa_adpcm.cpp` | |

## F-CD — disc reads

| hop | owner | title |
|---|---|---|
| 1 | `psx/cd/stock_libcd.cpp:StockLibcd::bind` — stock libcd entries bound at the title's addresses; `GuestInterruptLibcd` when the guest's INT1 delivers readiness, its synchronous read's completion due after the drive time or, for a title whose loads carry no drive wait, at once (`Completion::timing`, `ReadTiming`); a command run here latches the interrupt edge it raises (`Core::irqStatLatch`), as a guest controller write does (issue 0186); a Pause or Stop sent while the previous one is still being received executes that one first, as libcd waits out BUSYSTS (`CdController::issueCommand`, issue 0200); an owed read completion becomes current only with no response queued ahead of it and outside an interrupt dispatch (`psx/cd/cd_ready_delivery.cpp:OwedCompletionHold` around `Hle::irqPoll`), so the framework delivers it before the guest's own CD handler, which has no libcd read state for it, can acknowledge it unseen (issue 0204); a command's result buffer gets the drive status byte (checked 2026-12-15 on Tomba! 2's movies, title music and area loads and Spyro 1-3's XA music: Spyro 1 reads only `CdlGetlocP`'s bytes, Spyro 2 passes no result buffer) | `registerOverrides` |
| 2 | `psx/cd/cdc_native.cpp:CdController` — the CD controller over `psx/cd/disc.cpp:Disc`, opened when the title boots, over a CHD or a .bin/.cue (`psx/cd/cue_image.cpp:CueImage`); CHD hunks decoded ahead by `psx/cd/hunk_reader.cpp:HunkReader` | |
| 3 | `psx/core/guest_code_module.cpp:publishLanding` → `GameRuntime::guestCodeModuleWindow` — a module landed in its window | `guestCodeModuleWindow` |
| 4 | `psx/cd/cd_stock_read_completion.cpp:announceStockReadLanding` → `GameRuntime::stockCdReadLanded` | `stockCdReadLanded` |

## F-AUDIO — SPU and XA

| hop | owner | title |
|---|---|---|
| 1 | `psx/audio/spu_audio.cpp:SpuAudio::frame` → `GameRuntime::audio` (`TitleAudio::mixFrame`) → `psx/audio/host_audio_output.cpp:HostAudioOutput::Stream` | `audio` |
| 2 | `psx/audio/spu_device.cpp`, `psx/audio/xa_stream.cpp:XaStream` — the SPU and the XA streamer; `psx/audio/spu_beetle.cpp` runs the SPU to the guest's emulated time at every register and DMA access, and to the next sample before a KON/KOFF latch written with no time between is rewritten (issue 0183) | |

## F-LOAD — loading removal

| hop | owner | title |
|---|---|---|
| 1 | `psx/cd/stock_libcd.cpp:StockLibcd::read` — a stock `CdRead` lands whole and synchronously; a landing inside the runtime's code-module window activates it like a DMA3 transfer (`announceStockReadLanding` → `code_module::publishLanding`) | |
| 2 | `psx/frame/frame_pacer.cpp:FramePacer::plan` — no host sleep while `Game::fastForwarding` | |

## F-SAVE — cards and states

| hop | owner | title |
|---|---|---|
| 1 | `psx/platform/memcard.cpp:Memcard::resolvePath` — card path from `PSXPORT_CARD` for every title, else `card.mcr` in `psx/game/game.cpp:Game::userDataDirectory` (`<user data>/<userDataName or slug>/`, shared with bug reports; a missing card starts from the pre-2026-12-18 shared `psxport/` card and that title's autosave copies, `card_autosave.cpp:CardAutosave::adoptEarlier`); agent runs get `scratch/saves/card.mcr` from `tools/port/launch_environment.py:agent_environment` | `hostIdentity` (`userDataName`) |
| 2 | `psx/state/machine_state.cpp:MachineState::titlePort` → `GameRuntime::nativeState` | `nativeState` |
| 3 | `psx/state/state_file.h:StateFile` — the state file and its required sections | |
| 4 | `psx/platform/card_autosave.cpp:CardAutosave` — a title save its own routine wrote (`keptThrough` a new file, `keptWrite` over a file, `keptBytes`) kept as the newest host copy plus three backups, the card put back, the icon shown; the autosave file a title writes (`slot`: the newest copy while the card holds it, else the highest free number) and the newest save for Continue (`newest`); the menu's restore rows | `autosaves`, `Game::cardAutosave` |

## F-MODS — mods made by players (plan 0329)

| hop | owner | title |
|---|---|---|
| 1 | `psx/mods/player_mods.cpp:PlayerMods::start` — reads `<user data>/mods` and its list once the disc is open, and lays the counting mods' changes over the disc (`DiscEdits`, `Disc::setLayer`); a mod that does not fit is refused with a line | `takesDiscMods` |
| 2 | `psx/game/disc_executable.cpp` — the executable is authenticated as the player's disc has it, then changed by `PlayerMods::editFile` | |
| 3 | `PlayerMods::changedCode` → `psx/mods/changed_code.cpp:ChangedCode::function` — a guest function a mod changes runs as changed: the title leaves out its native version | asks it where it binds overrides |
| 4 | `PlayerMods::text`, `value`, `fonts` — the port's own words, a title's numbers and the letters, live | uses them where it draws |
| 5 | `psx/mods/hd_textures.cpp:HdTextures::useMods` → `psx/present/texture_replacements.*` — the mods' pictures, live | |
| 5a | `psx/audio/xa_stream.cpp:XaStream::decodeAndStoreSector` → `psx/mods/voice_clips.cpp:VoiceClips::replace` — the mods' voices, live | |
| 6 | `ui/player_mod_rows.cpp:PlayerModRows` — the Mods page; the restart row ends the session with `TitleSession::End::Restart` | a `player_mods` row in `menu.rml` |
| 7 | `psx/state/quick_save.cpp` — a quick save names the mods it was made with and loads only with them | |
| 8 | `psx/mods/mod_maker.cpp:makeMod` — `--make-mod <original> <changed> <folder>` | |

## F-DEBUG — control channel and dev menus

| hop | owner | title |
|---|---|---|
| 1 | `psx/debug/debug_commands.cpp:DebugCommands::run` → `psx/game/title_debug_menu.cpp:TitleDebugMenu::run` over `GameRuntime::debugMenu` — the title's verbs, typed parameters and refusals; `help` lists them | `debugMenu` |
| 2 | `ui/title_debug_rows.cpp:TitleDebugRows` — the Debug tab's sections, readouts, parameter and run rows and the About lines, generated from the same `TitleDebugMenu`; a run row sends the line its selections spell through hop 1 | |
| 3 | `psx/game/title_debug_menu.cpp:TitleDebugMenu::soundTest` — `music <track>`, `music-stop` and the now-playing readout over `TitleAudio` track names | `TitleAudio::trackName` |
| 3a | `psx/game/title_debug_menu.cpp:TitleDebugMenu::warp` — the title's `WarpCatalogue`: picker labels (`homeworld`, `level`, `arrival`) and a tree of `WarpPlace`s whose leaves are arrivals at one depth, built once from guest data when the title's builder first returns places. `warp <path>` takes names (any case) or indices joined by `/` (`warp Artisans/Stone Hill/portal`, `warp 0/1/1`); `warp ?` or a path ending in `?` lists the tree under it; a refusal names the valid children. An arrival only arms the title's frame-boundary request, which goes through the game's own load/transition owner; the `[warp] <path>: <reply>` log line carries the title's own reply (a refusal included), so an arrival is proven by the title's apply line, not by it. The verb sits in no section: the verbs and readouts a title registers after `warp(...)` stay in the section open before it. The Debug tab shows one cascading picker per level and Go (`TitleDebugRows::warpGo`, which sends the numeric path through hop 1) | `debugMenu` (`warp(...)`) |
| 5 | `psx/debug/bug_report_session.h:BugReportSession` — the in-app bug report: the reference frame sealed at `FramePresenter::commit`, the last second of presents from `render/present_clip.h:PresentClip`; only the Game holding player input takes P / '.' / B (`input/pad_input.cpp:Pad::pollHostInput`) from the process's one `HostInput` | |
| 5a | `psx/debug/crash_report.h:CrashReport` — a crash's bug report: armed by `BugReportSession` once a title's pad session starts in a shown run (or one naming `PSXPORT_BUG_REPORT_DIR`), it writes report.json, README.md, settings.ini and the start card into a draft (`lucent::bug_report::Draft::commit_deferred`); `platform/watchdog.cpp` hands its fault, timeout and spin text to it from the handler, which writes backtrace.txt, copies the log tail and the streamed pad recording (`Pad::recordingFile`) and moves the draft to `<stamp>-crash` through `watchdog_host`'s handler-safe file calls | |
| 6 | `psx/debug/debug_commands.cpp` `key`/`text`/`mouse`/`gamepad`/`touch` → `input/input_injection.cpp:InputInjection` — SDL events pushed into the window's queue on the main thread; a modifier key sets SDL's modifier state, so a chord is the modifier `down`, the key, the modifier `up`; `key`/`mouse`/`touch`/`gamepad` taps last the player Game's input turns (`Pad::pollHostInput`), the pause loop's included; the guest-pad verbs `tap`/`press`/`release`/`hold` press the virtual gamepad through `Pad::injectButtons`, the one press entry for the channel and title drivers alike, a `tap` lasting pad frames the guest is served (`Pad::serviceFrame`), so a paused run holds it; a press is refused while a pad replay owns input or another Game (a picker preview panel) holds the player's input, and `PSXPORT_PAD_NOPAD` leaves the virtual pad open | |
