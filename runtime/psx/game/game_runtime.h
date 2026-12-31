// game_runtime.h — the title interface: one GameRuntime subclass per title, called through virtuals.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "art_scene.h"
#include "camera_stick.h"
#include "escape_key.h"
#include "execution_exit.h"
#include "field_cadence.h"
#include "guest_address_range.h"
#include "guest_packet_pool_windows.h"
#include "host_input.h"
#include "input_phase.h"
#include "key_layout.h"
#include "pad_delivery.h"
#include "psx_exe_image.h"
#include "title_settings.h"
#include "touch_layout.h"
#include "visible_lines.h"

class Core;
class Game;
namespace psx::cd {
class Disc;
struct StockReadLanding;
} // namespace psx::cd
namespace psx::present {
class CropUiLayers;
class GuestWidescreenProjection;
struct OutlineFont;
class OutlineGlyphs;
class ReplayFrame;
} // namespace psx::present
namespace psx::state {
class NativeStatePort;
} // namespace psx::state
namespace psx::mods {
class ModelSlots;
} // namespace psx::mods
namespace psx::ui {
struct MenuSkin;
} // namespace psx::ui

namespace psx::game {

class TitleDebugMenu;

// Where a title's player files live: Game::userDataDirectory, its memory card and bug reports.
// A title screen that is a scene (GameRuntime::panelScene): the share of each side inside the black borders the game
// leaves around it, which stay outside the panel.
struct PanelScene {
  double litWidth = 1.0;
  double litHeight = 1.0;
  // Guest time from `panelSceneShowing` until it makes a good still picture: its fade or its logo's flight is over.
  std::uint32_t settleMs = 0;
};

struct HostIdentity {
  const char *userDataName = nullptr; // one path component under the OS user-data root; null is "psxport"
};

class FrameDriver {
public:
  virtual ~FrameDriver() = default;

  // One finite native frame: one guest turn and exactly one presentation commit. Never runs a
  // guest-owned frame loop or libetc VSync. `frame` counts host fields from 1.
  virtual void stepFrame(Core &core, uint32_t frame) = 0;

  // Past the title's boot prefix (logos, loading and publisher cards). The picker asks before it shows
  // a panel; a driver with no prefix is past it from its first frame.
  virtual bool pastBootPrefix() const {
    return true;
  }
};

// A title's per-Core state, created with each Game and destroyed with it.
class TitleSessionState {
public:
  virtual ~TitleSessionState() = default;
  TitleSessionState(const TitleSessionState &) = delete;
  TitleSessionState &operator=(const TitleSessionState &) = delete;
  TitleSessionState(TitleSessionState &&) = delete;
  TitleSessionState &operator=(TitleSessionState &&) = delete;

protected:
  TitleSessionState() = default;
};

// A title's own music engine and sound test, mixed over the SPU's output.
class TitleAudio {
public:
  virtual ~TitleAudio() = default;

  // Adds the title's music to `frames` stereo frames the SPU already rendered into `pcm`.
  virtual void mixFrame(std::int16_t *pcm, int frames) = 0;
  // The sound-test track playing now; empty when stopped.
  virtual std::string_view nowPlayingName() const {
    return {};
  }
  // The sound test's tracks; an empty name shows as its number.
  virtual int trackCount() const {
    return 0;
  }
  virtual std::string_view trackName(int track) const {
    (void)track;
    return {};
  }
  // Plays sound-test track `track`, or stops on a negative value.
  virtual void soundTestPlay(int track) {
    (void)track;
  }
};

class GameRuntime {
public:
  virtual ~GameRuntime() = default;
  GameRuntime(const GameRuntime &) = delete;
  GameRuntime &operator=(const GameRuntime &) = delete;
  GameRuntime(GameRuntime &&) = delete;
  GameRuntime &operator=(GameRuntime &&) = delete;

  // ---- Boot

  // Maps the authenticated executable and sets its entry registers; a refusal leaves Core unchanged.
  virtual psx::cpu::PsxExeLoadResult admitExecutable(Core &core, std::span<const std::uint8_t> bytes);
  // Runs before the first frame. The default starts at the EXE header entry `admitExecutable` set; a
  // title that replays crt0 calls psx::game::Crt0Boot with its own addresses.
  virtual void startProgram(Core &core) {
    (void)core;
  }
  virtual void registerOverrides(Game &game) = 0;
  virtual std::unique_ptr<TitleSessionState> createSession(Game &game);
  virtual std::unique_ptr<FrameDriver> createFrameDriver(Game &game);

  // ---- Hardware services the title owns

  // Hands the host pad packet to the guest. The default leaves it to the guest's own SIO0 driver; a
  // title whose driver polls fixed buffers calls psx::input::StockPadBuffers.
  virtual void deliverPad(Core &core, const psx::input::PadDelivery &delivery) {
    (void)core;
    (void)delivery;
  }
  // Port 1's packet for this pad frame as the title should see it, asked once a frame. A digital answer to an analog
  // packet reaches the guest both ways, through deliverPad and from the pad on SIO0.
  virtual psx::input::PadPacket padAnswer(Core &core, const psx::input::PadPacket &packet) {
    (void)core;
    return packet;
  }
  // The active-low buttons of a further player's controller (port 1 is player 2) as the title should see them, asked
  // once a frame; player 1's go through padAnswer.
  virtual std::uint16_t playerButtons(Core &core, std::uint32_t port, std::uint16_t mask) {
    (void)core;
    (void)port;
    return mask;
  }
  // The title's pad decoder reads a DualShock's analog packet (ID 0x73 and its stick bytes), found in its own pad
  // code. The pad then answers in analog mode, and the left stick moves the stick bytes, not the d-pad.
  virtual bool analogPad() const {
    return false;
  }
  // A title feature (a camera) reads port 1's right stick through Pad::cameraStick(); the analog packet then carries
  // it centred, so the guest does not act on it too.
  virtual bool hostOwnsRightStick() const {
    return false;
  }
  // What the right stick does to the title's camera; the settings menu gains an inversion row for each axis. Fixed for
  // the title's life.
  virtual psx::input::CameraStickAxes cameraStickAxes() const {
    return psx::input::CameraStickAxes::None;
  }
  // A title camera turns by Pad::mouseLook(): the window holds the mouse while the title is played, and the settings
  // menu gains the mouse rows. Fixed for the title's life.
  virtual bool mouseLook() const {
    return false;
  }
  // The title's keyboard, mouse and controller controls, planned for each (plan 0282). The player can
  // change every one. Static, and fixed for the title's life; a title that names none gets the framework's.
  virtual psx::input::KeyLayout keyLayout() const {
    return {};
  }
  // What Esc does on the screen the game shows now: its own pause button in play, its back button in a menu of its
  // own, else the port's menu. A pause menu has an OPTIONS row that opens the port's menu.
  virtual psx::input::EscapeStep escapeStep(Core &) const {
    return {};
  }
  // A scene or screen besides a native movie that one button ends; then Esc, Enter, Space and the controller's Start, A
  // and B are that button too, and the corner names the key.
  virtual bool skippable(Core &) const {
    return false;
  }
  virtual std::uint16_t skipButton(Core &) const {
    return psx::input::kButtonStart;
  }
  // A screen that takes Start alone, such as PRESS START: there Confirm presses Start too.
  virtual bool waitsForStart(Core &) const {
    return false;
  }
  // The title's own touch controls; one that names none gets a PlayStation pad drawn on the screen.
  virtual psx::input::TouchLayout touchLayout() const {
    return {};
  }
  // Which of its buttons mean something at this moment, a bit for each by its place in the layout: a weapon change once
  // there are two weapons, a power once it is carried, one set in play and another in menus.
  virtual std::uint32_t touchButtonsShown(Core &) const {
    return ~0u;
  }
  // Controller ports the title reads: 1, the console's two (psx::input::kPadPorts), or four through a multitap
  // (kMaxPadPorts). Past one, each further controller drives the next port instead of adding into port 1.
  virtual std::uint32_t padPorts() const {
    return 1;
  }
  // Past one port, the keyboard and the touch buttons have port 1 to themselves and the first controller drives port
  // 2, so that two people play with one controller.
  virtual bool keyboardPlaysAlone() const {
    return false;
  }
  // A synchronous stock CdRead landed its payload; the bytes are written and already invalidated.
  virtual void stockCdReadLanded(Core &core, const psx::cd::StockReadLanding &landing) {
    (void)core;
    (void)landing;
  }
  // Guest RAM the title loads runtime code modules into; a CD transfer landing there becomes an image.
  virtual GuestAddressRange guestCodeModuleWindow() const {
    return {};
  }
  // The title's packet pool now; OtAttr attributes only stores inside it. Read once per
  // logic frame and again after a store to one of its sources. Empty: the pool is not reverse-engineered.
  virtual std::optional<psx::gpu::PacketPoolExtent> packetPool(Core &core) const {
    (void)core;
    return std::nullopt;
  }

  // ---- Presentation

  // Whether Record presents get 60 fps in-betweens.
  virtual bool interpolates() const {
    return false;
  }
  // The title's replayed in-betweens; null when every in-between shows S as drawn.
  virtual psx::present::ReplayFrame *replayFrame(Core &core) {
    (void)core;
    return nullptr;
  }
  // The sealed logic frame is a cut (camera cut, scene change, teleport); its in-between is the frame.
  virtual bool sealedFrameIsCut(Core &core) const {
    (void)core;
    return false;
  }
  // The host deadline a present representing `cadence` is shown at, delivering its simulated fields; a title
  // whose field scheduler already advances the devices only plans it. nullopt when unpaced.
  virtual std::optional<double> presentDeadline(Core &core, frame::FieldCadence cadence);
  // The lines of the field the title's picture fills; they span the screen's height. All of them by default.
  virtual psx::present::VisibleLines visibleLines() const {
    return {};
  }
  // Optional title-owned guest projection.
  virtual const psx::present::GuestWidescreenProjection *guestWidescreenProjection() const {
    return nullptr;
  }
  // The title's UI naming for crop widescreen; a title without one is not offered Crop.
  virtual const psx::present::CropUiLayers *cropUiLayers(Core &core) const {
    (void)core;
    return nullptr;
  }
  // Whether mods may change the files of its disc: it leaves out the natives of the guest functions they change
  // (mods::PlayerMods::changedCode).
  virtual bool takesDiscMods() const {
    return false;
  }
  // The title's bitmap fonts and its naming of the packets that draw them, drawn from outline fonts above native scale
  // (plan 0207); a title without both draws its bitmaps. Asked as each frame seals: a font's page and glyph
  // rectangles may follow the guest's own tables.
  virtual std::span<const psx::present::OutlineFont> outlineFonts(Core & /*core*/) const {
    return {};
  }
  virtual const psx::present::OutlineGlyphs *outlineGlyphs(Core &core) const {
    (void)core;
    return nullptr;
  }
  // The guest models a visual pack may replace (plan 0204); null when the title names none.
  virtual const psx::mods::ModelSlots *modelSlots(Core & /*core*/) const {
    return nullptr;
  }
  // The selector panel's picture, read from the title's own disc (psx::present::drawArt); none by default.
  virtual std::optional<psx::present::ArtScene> panelArt(psx::cd::Disc &disc) const {
    (void)disc;
    return std::nullopt;
  }

  // For a title whose title screen is a scene and not a painting: its selector panel is that screen, running. None by
  // default, which keeps `panelArt`. While `Game::reachingScene` the title takes the shortest way of its own from
  // power-on to `panelSceneShowing`; while `Game::nobodyPlays` it draws no "press start".
  virtual std::optional<PanelScene> panelScene() const {
    return std::nullopt;
  }
  virtual bool panelSceneShowing(Core & /*core*/) const {
    return false;
  }
  // The buttons (kButton bits, active high) this title holds down at pad frame `padFrame` of that way.
  virtual std::uint16_t panelSceneButtons(Core & /*core*/, std::uint32_t /*padFrame*/) const {
    return 0;
  }

  // The guest picture covers only the native width, so the present samples those columns alone.
  virtual bool guestPictureIsNativeWidth(const Game &game) const {
    (void)game;
    return false;
  }

  // The title's own overlay menu (psxport_add_menu_skin); null shows the framework's. It outlives every Game.
  virtual const psx::ui::MenuSkin *menuSkin() const {
    return nullptr;
  }

  // ---- Debug and run

  // The title's debug verbs, readouts, sound test and About lines; outlives every Game.
  virtual const TitleDebugMenu &debugMenu() const = 0;
  virtual TitleAudio *audio(Core &core) const {
    (void)core;
    return nullptr;
  }
  // The screen or game state taking input, keying pad recordings (input_phase.h).
  virtual std::uint64_t inputPhase(Core &core) const {
    (void)core;
    return psx::input::kUnkeyedPhase;
  }
  // Native owners' state for the machine save state; null when the title keeps none outside guest RAM.
  virtual psx::state::NativeStatePort *nativeState(Core &core) const {
    (void)core;
    return nullptr;
  }
  // Title lines after the framework's run-complete report.
  virtual void reportRun(Core &core) const {
    (void)core;
  }
  // ---- Identity data
  virtual const HostIdentity *hostIdentity() const {
    return nullptr;
  }
  // Whether the title autosaves through Game::cardAutosave, which gives the menu its backup rows.
  virtual bool autosaves() const {
    return false;
  }
  // Whether the player has quick save and quick load here (psx::state::QuickSave): yes once a state saved in play is
  // seen to resume in this title.
  virtual bool quickSaves() const {
    return false;
  }
  // Whether a state saved at this moment resumes; no on a screen whose native state is not in one.
  virtual bool quickSaveReady(Core &) const {
    return true;
  }
  // Whether a quick save may replace the game at this moment, which a front end that cannot be saved may still allow.
  virtual bool quickLoadReady(Core &core) const {
    return quickSaveReady(core);
  }
  // Stepped settings-menu rows; the span outlives every Game.
  virtual std::span<const TitleIntSetting> titleIntSettings() const {
    return {};
  }
  // Whether the menu has the Vanilla, Modern and Reimagined presets (psx::game::Presets); every setting then says what
  // it is in each (TitleIntSetting::preset).
  virtual bool offersPresets() const {
    return false;
  }
  // Whether the menu offers `value` of `setting` now; a title leaves out a choice the player has not earned. A setting
  // with nothing offered but its first value has no row.
  virtual bool offersTitleSettingValue(Core &core, const TitleIntSetting &setting, long value) const {
    (void)core;
    (void)setting;
    (void)value;
    return true;
  }

protected:
  GameRuntime() = default;
};

} // namespace psx::game
