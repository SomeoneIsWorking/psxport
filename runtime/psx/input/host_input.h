// host_input.h — class psx::input::HostInput: the ONE owner of this process's host input.
//
// WHAT IT OWNS, and nothing else:
//   * the SDL event queue drain — every pump site goes through the same function;
//   * the delivered host key and mouse button state, one bit per KeyCode;
//   * the keys and controller buttons that press the PSX buttons (KeyMap);
//   * the SDL gamepads: open, hotswap, close, and their contribution to the button mask;
//   * the on-screen touch pad (TouchPad): it sees every event first, and its held buttons go to port 1;
//   * the button glyphs of the device last pressed (GlyphSet);
//   * which overlay takes the events: the one of the Game holding the player's input;
//   * whether the GAME or the overlay currently owns the keyboard;
//   * the mouse's motion while a title camera looks with it, and the window's mouse capture for it;
//   * the P / '.' / B debug-key edges, latched here and acted on by whoever owns the action;
//   * the control channel's injected input, pushed into the same queue (InputInjection), and the one
//     PSX-to-SDL gamepad binding that both reads controllers and presses PSX buttons on the virtual pad.
//
// It knows nothing about the PSX guest, the pad packet, the frame clock, a recording or a replay:
// those belong to psx::input::Pad, which consumes the mask this owner produces. One per process, like
// the window whose queue it drains: every Game of the process (the picker and its panels, a title)
// reads this one, so a key's press and release always land in the same state.
#pragma once
#include "glyph_set.h"
#include "input_injection.h"
#include "key_map.h"
#include "mouse_look.h"
#include "pad_delivery.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

class RmlOverlay;
class Pad;
struct SDL_Gamepad; // opaque; only held as pointers (SDL build only)
namespace psx::render {
class RenderWindow;
}

namespace psx::input {

// The digital pad's button bits; masks are active-low, so nothing pressed is every bit set.
inline constexpr std::uint16_t kNoButtons = 0xFFFFu;
inline constexpr std::uint16_t kButtonSelect = 0x0001u;
inline constexpr std::uint16_t kButtonL3 = 0x0002u;
inline constexpr std::uint16_t kButtonR3 = 0x0004u;
inline constexpr std::uint16_t kButtonStart = 0x0008u;
inline constexpr std::uint16_t kButtonUp = 0x0010u;
inline constexpr std::uint16_t kButtonRight = 0x0020u;
inline constexpr std::uint16_t kButtonDown = 0x0040u;
inline constexpr std::uint16_t kButtonLeft = 0x0080u;
inline constexpr std::uint16_t kButtonL2 = 0x0100u;
inline constexpr std::uint16_t kButtonR2 = 0x0200u;
inline constexpr std::uint16_t kButtonL1 = 0x0400u;
inline constexpr std::uint16_t kButtonR1 = 0x0800u;
inline constexpr std::uint16_t kButtonTriangle = 0x1000u;
inline constexpr std::uint16_t kButtonCircle = 0x2000u;
inline constexpr std::uint16_t kButtonCross = 0x4000u;
inline constexpr std::uint16_t kButtonSquare = 0x8000u;
inline constexpr std::uint16_t kButtonDirections = kButtonUp | kButtonRight | kButtonDown | kButtonLeft;

// One PSX button by name (select, l3, start, up, triangle or t, circle or o, cross or x, square or sq, ...), or 0.
std::uint16_t buttonNamed(std::string_view name);

class QuitScope;
class TouchPad;

// A host controller stick, raw SDL axis values (-32768..32767, +x right, +y down); zero is centred.
struct StickAxes {
  std::int16_t x = 0;
  std::int16_t y = 0;
};

// One stick axis for a camera: 0 inside SDL's suggested resting dead zone, then -1..1 from its edge to full travel.
inline double stickDeflection(std::int16_t axis) {
  constexpr int kDeadZone = 8000;
  constexpr int kAxisMax = 32767;
  const int value = std::max(static_cast<int>(axis), -kAxisMax);
  const int magnitude = value < 0 ? -value : value;
  if (magnitude <= kDeadZone) {
    return 0.0;
  }
  const double past = static_cast<double>(magnitude - kDeadZone) / static_cast<double>(kAxisMax - kDeadZone);
  return value < 0 ? -past : past;
}

// The analog packet's bytes for a pair of host sticks: the axis's top byte, offset so zero lands on 0x80.
inline AnalogSticks analogSticks(StickAxes left, StickAxes right) {
  const auto byte = [](std::int16_t axis) {
    return static_cast<std::uint8_t>((static_cast<std::int32_t>(axis) + 0x8000) >> 8);
  };
  return {.rightX = byte(right.x), .rightY = byte(right.y), .leftX = byte(left.x), .leftY = byte(left.y)};
}

// The guest ports of a poll and who shares port 1.
struct PortSharing {
  std::uint32_t count = 1;
  bool keyboardAlone = false; // GameRuntime::keyboardPlaysAlone
};

// One poll per controller port: the active-low mask, the sticks, and the direction bits (active high) that only
// the left stick pressed, which a title reading the analog packet gets as stick bytes instead. Also whether any
// device sits there; port 1 always has the keyboard.
struct HostPads {
  std::uint16_t masks[kMaxPadPorts] = {kNoButtons, kNoButtons, kNoButtons, kNoButtons};
  std::uint16_t stickDirections[kMaxPadPorts] = {};
  StickAxes leftSticks[kMaxPadPorts] = {};
  StickAxes rightSticks[kMaxPadPorts] = {};
  bool present[kMaxPadPorts] = {true};
};

class HostInput {
public:
  // Brings SDL's gamepad subsystem up for the process: its device scan takes hundreds of ms, so never mid-run.
  HostInput();
  ~HostInput();
  HostInput(const HostInput &) = delete;
  HostInput &operator=(const HostInput &) = delete;

  // Each Game's overlay, from its construction to its destruction. Events go to the live one, the
  // overlay of the Game holding the player's input; with none live, events are still drained and recorded.
  void attachOverlay(RmlOverlay *overlay);
  void detachOverlay(const RmlOverlay *overlay);
  // Pad::setPlayerInputSuppressed: whether this overlay's Game holds the player's input.
  void setOverlayLive(const RmlOverlay *overlay, bool live);

  // Drain the host event queue: record every delivered key into the state below, hand every event to
  // the overlay, and hand a window close to the attached QuitScope.
  //
  // EVERY site that pumps host input calls this, directly or through poll(). Two drains of one queue
  // is how an event gets consumed by the wrong owner — a press that arrived while a guest draw was
  // presenting is lost if the present-path drain is the only one that learns about it, and a window
  // close is ignored if the other drain swallowed it. One function, any number of call sites, each
  // event delivered exactly once to each consumer. Safe to call several times per frame.
  //
  // With no QuitScope attached a window close ends the process.
  void drainEvents();

  // End the run as a window close does.
  void requestQuit();

  // The run that owns its end; null detaches.
  void attachQuitScope(QuitScope *scope) {
    mQuitScope = scope;
  }

  // The active-low PSX button masks for this frame, from the host keyboard and every connected
  // controller. Drains first, so a caller only ever has to pump here.
  //
  // With one port everything adds into port 1. With more, the keyboard and the first physical controller drive
  // port 1, each further physical controller the next port, and each virtual gamepad its own port. With the keyboard
  // alone on port 1 every physical controller goes one port further.
  //
  // `shown` says the window is mapped for a player. An unmapped tool window reads the same queue, which only
  // injected events reach, and opens only virtual gamepads, so a connected controller never steers a tool run.
  HostPads poll(bool shown, PortSharing ports);

  // Whether a key, mouse button or controller button of the action is down, as the last poll found the game's input.
  bool actionDown(std::string_view id) const;

  // Whether the Game holding the player's input looks with the mouse now. While it does, motion adds up here and a
  // shown window with the focus holds the mouse; an unmapped window never does, and only injected motion reaches it.
  // Letting go drops the motion not taken.
  void followMouseLook(psx::render::RenderWindow &window, bool wanted);
  // The motion since the last take.
  MouseMotion takeMouseMotion();

  // The control channel's keys, mouse, touch and virtual gamepad, delivered through drainEvents and poll.
  InputInjection &injection() {
    return mInjection;
  }
#ifdef PSXPORT_SDL
  // The on-screen pad, which the present draws over the window.
  TouchPad &touchPad() {
    return *mTouchPad;
  }
  // The touch controls of the title being played, and its buttons that mean something now (TouchPad::showButtons).
  void useTouch(const TouchLayout &layout, std::uint32_t shown);
#endif
  // The prompts' glyphs, of the keyboard, gamepad or touch buttons the player last pressed.
  const GlyphSet &glyphs() const {
    return mGlyphs;
  }
  KeyMap &keys() {
    return mKeys;
  }
  // Take the P (pause / resume) edge a poll detected, and the '.' (freeze, advance one frame) edge.
  // Latched until taken, so one press is one action whichever Game's poll saw it. Taking is separate from asking
  // because the ACTION is not this owner's: the debug channel owns pause and step state (DbgServer::togglePause /
  // addStep).
  bool takePauseRequest() {
    const bool requested = mPauseRequested;
    mPauseRequested = false;
    return requested;
  }
  bool takeFrameStepRequest() {
    const bool requested = mFrameStepRequested;
    mFrameStepRequested = false;
    return requested;
  }
  // Enter, Space, or a controller's A, B or Start, whatever the title binds them to: what skips a movie or a scene.
  bool skipKeyDown() const;
  // The B (file a bug report) edge; the action is psx::debug::BugReportSession's.
  bool takeBugReportRequest() {
    const bool requested = mBugReportRequested;
    mBugReportRequested = false;
    return requested;
  }

private:
  friend class ::Pad;
  // PSX buttons (kButton bits, active high) on port `port`'s virtual gamepad, through the binding the controllers are
  // read with; a tap holds for `holdFrames` pad frames the guest samples. Reached only through Pad::injectButtons.
  std::string padButtons(std::uint16_t bits, InjectedPress press, int holdFrames, std::uint32_t port);
  std::string padButton(std::uint16_t bit, InjectedPress press, int holdFrames, std::uint32_t port);
#ifdef PSXPORT_SDL
  bool keyDown(int scancode) const;
  // A debug key's state; false while the player has bound the key to a button.
  bool debugKeyDown(int scancode) const;
  void noteHostKey(int scancode, bool down);
  bool codeDown(KeyCode code) const;
  // A notch of the wheel has no release: it holds its KeyCode for a moment, long enough for a 30 fps game to read, and
  // then lets go for as long, so each notch is a press of its own.
  void turnWheel();
  bool wheelHeld(KeyCode key) const;
  void rescanControllers(bool shown);
  // PSXPORT_PAD_NOPAD: ignore every physical controller and use the keyboard only, for a machine where a
  // connected or phantom pad reports a drifting analog stick and cannot be unplugged. The virtual pad stays open.
  bool noPadRequested();
  // The press that closes the overlay's menu is the menu's: a button down when the overlay lets go of the input
  // reaches the game only after it is released.
  void withholdMenuPresses(HostPads &pads, bool gameOwnsInput);
#endif

  struct AttachedOverlay {
    RmlOverlay *overlay;
    bool live;
  };
  // The overlay of the Game holding the player's input, or null.
  RmlOverlay *liveOverlay() const;

  std::vector<AttachedOverlay> mOverlays;
  InputInjection mInjection;
  KeyMap mKeys;
  GlyphSet mGlyphs{mKeys};

#ifdef PSXPORT_SDL
  // The delivered host key state, fed from the events themselves rather than from SDL's keyboard array
  // (see poll()), and the mouse buttons after the keys. Every code that arrives is bounds-checked.
  static constexpr int kHostKeyStates = kKeyCodes;
  bool mKeyDown[kHostKeyStates] = {};
  // Up and down: notches not yet played, and SDL_GetTicks when the one playing is let go.
  struct Wheel {
    int notches = 0;
    std::uint64_t until = 0;
  };
  Wheel mWheel[2];
  bool mGameOwnsInput = false; // as the last poll found it

  std::unique_ptr<TouchPad> mTouchPad;

  // Up to kMaxGamepads simultaneously open controllers, hotswap-aware.
  static constexpr int kMaxGamepads = 4;
  SDL_Gamepad *mGamepads[kMaxGamepads] = {};
  int mGamepadInstance[kMaxGamepads] = {-1, -1, -1, -1}; // SDL_JoystickID per slot (-1 = empty)
  // Physical controllers in the order they were first pressed; with two ports the first takes port 1. A device
  // nobody presses (a duplicate or phantom pad) never takes a port.
  std::vector<int> mPortClaims;
  bool mGamepadSubsystem = false;    // this owner's reference on SDL_INIT_GAMEPAD
  bool mPadsChanged = true;          // a gamepad was added or removed since the last scan
  bool mPhysicalPadsScanned = false; // whether the last scan admitted physical pads
  int mNoPad = -1;                   // PSXPORT_PAD_NOPAD cache (-1 = not read)
  bool mPrevPauseKey = false;        // P / '.' debug-key edge detectors
  bool mPrevStepKey = false;
  bool mPrevBugReportKey = false;
  bool mPadDirsWarned = false;                   // "controller is driving directions" once-notice
  bool mOverlayHeldInput = false;                // the last poll's input was the overlay's
  std::uint16_t mMenuPresses[kMaxPadPorts] = {}; // active high: down since the overlay let go
#endif

  bool mMouseLooking = false;
  MouseMotion mMouseMotion;

  bool mPauseRequested = false;
  bool mFrameStepRequested = false;
  bool mBugReportRequested = false;
  QuitScope *mQuitScope = nullptr;
};

// A window close recorded for the loop that owns the run, which decides what ending it means.
class QuitScope {
public:
  QuitScope() = default;
  QuitScope(const QuitScope &) = delete;
  QuitScope &operator=(const QuitScope &) = delete;

  void request() {
    requested_ = true;
  }
  bool requested() const {
    return requested_;
  }
  // Taken, so a later run in this process does not end on its first field.
  bool take() {
    const bool requested = requested_;
    requested_ = false;
    return requested;
  }

private:
  bool requested_ = false;
};

} // namespace psx::input
