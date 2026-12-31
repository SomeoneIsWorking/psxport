// host_input.cpp — psx::input::HostInput: the SDL event drain, the delivered host key state, the
// gamepads, and the PSX active-low button mask they add up to.
#include "host_input.h"
#include "config_vars.h"
#include "diagnostic_config.h" // PSXPORT_PAD_NOPAD
#ifdef PSXPORT_SDL
#include "input_binding.h"
#include "touch_pad.h"
#endif
#include "render_window.h"
#include "rmlui_overlay.h"
#include <lucent/log.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>

#ifdef PSXPORT_SDL
#include <SDL3/SDL.h>
#include <stdlib.h> // atoi (PSXPORT_PAD_NOPAD parse)
#endif

std::uint16_t psx::input::buttonNamed(std::string_view name) {
  struct ButtonName {
    std::string_view name;
    std::uint16_t bit;
  };
  constexpr std::array kNames{
      ButtonName{"select", kButtonSelect}, ButtonName{"l3", kButtonL3},
      ButtonName{"r3", kButtonR3},         ButtonName{"start", kButtonStart},
      ButtonName{"up", kButtonUp},         ButtonName{"right", kButtonRight},
      ButtonName{"down", kButtonDown},     ButtonName{"left", kButtonLeft},
      ButtonName{"l2", kButtonL2},         ButtonName{"r2", kButtonR2},
      ButtonName{"l1", kButtonL1},         ButtonName{"r1", kButtonR1},
      ButtonName{"t", kButtonTriangle},    ButtonName{"triangle", kButtonTriangle},
      ButtonName{"o", kButtonCircle},      ButtonName{"circle", kButtonCircle},
      ButtonName{"x", kButtonCross},       ButtonName{"cross", kButtonCross},
      ButtonName{"sq", kButtonSquare},     ButtonName{"square", kButtonSquare},
  };
  for (const ButtonName &entry : kNames) {
    if (entry.name == name) {
      return entry.bit;
    }
  }
  return 0;
}

#ifdef PSXPORT_SDL
psx::input::HostInput::HostInput() : mTouchPad(std::make_unique<TouchPad>()) {
  // A finger is the touch pad's; SDL would otherwise also click the overlay with it.
  SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
  if (mTouchPad->seen()) { // a phone: the first prompts are the touch buttons'
    mGlyphs.noteTouch();
  }
  mGamepadSubsystem = SDL_InitSubSystem(SDL_INIT_GAMEPAD);
  if (!mGamepadSubsystem) {
    lucent::error("pad", "SDL_InitSubSystem(GAMEPAD) failed: {}; controllers disabled", SDL_GetError());
  }
}

psx::input::HostInput::~HostInput() {
  for (SDL_Gamepad *&gamepad : mGamepads) {
    if (gamepad != nullptr) {
      SDL_CloseGamepad(gamepad);
      gamepad = nullptr;
    }
  }
  if (mGamepadSubsystem) {
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
  }
}
#else
psx::input::HostInput::HostInput() = default;
psx::input::HostInput::~HostInput() = default;
#endif

void psx::input::HostInput::attachOverlay(RmlOverlay *overlay) {
  mOverlays.push_back({.overlay = overlay, .live = true});
}

void psx::input::HostInput::detachOverlay(const RmlOverlay *overlay) {
  std::erase_if(mOverlays, [overlay](const AttachedOverlay &attached) {
    return attached.overlay == overlay;
  });
}

void psx::input::HostInput::setOverlayLive(const RmlOverlay *overlay, bool live) {
  for (AttachedOverlay &attached : mOverlays) {
    if (attached.overlay == overlay) {
      attached.live = live;
    }
  }
}

RmlOverlay *psx::input::HostInput::liveOverlay() const {
  for (const AttachedOverlay &attached : mOverlays) {
    if (attached.live) {
      return attached.overlay;
    }
  }
  return nullptr;
}

#ifdef PSXPORT_SDL
namespace {
// A stick or trigger pushed this far is the player using that pad, not drift.
constexpr int kDeliberateAxis = 22000;

// F11, or Alt+Enter: the desktop's usual fullscreen keys.
bool fullscreenChord(const SDL_KeyboardEvent &key) {
  if (key.repeat) {
    return false;
  }
  const bool enter = key.scancode == SDL_SCANCODE_RETURN || key.scancode == SDL_SCANCODE_KP_ENTER;
  return key.scancode == SDL_SCANCODE_F11 || (enter && (key.mod & SDL_KMOD_ALT) != 0);
}
} // namespace
#endif

void psx::input::HostInput::drainEvents() {
#ifdef PSXPORT_SDL
  SDL_PumpEvents();
  SDL_Event event;
  while (SDL_PollEvent(&event)) {
    RmlOverlay *const overlay = liveOverlay();
    mTouchPad->setMenuOpen(overlay != nullptr && overlay->holdsInput());
    const bool touched = mTouchPad->event(event);
    if (event.type == SDL_EVENT_FINGER_DOWN && mTouchPad->visible()) {
      mGlyphs.noteTouch();
    }
    if (touched) {
      if (mTouchPad->takeMenuRequest() && overlay != nullptr) {
        overlay->escape();
      }
      continue;
    }
    // The chord is the player's, not the game's: Enter would also press Start.
    if (event.type == SDL_EVENT_KEY_DOWN && fullscreenChord(event.key)) {
      psx::config::setFullscreen(!psx::config::fullscreen());
      continue;
    }
    if (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) {
      noteHostKey(static_cast<int>(event.key.scancode), event.type == SDL_EVENT_KEY_DOWN);
    }
    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
      mGlyphs.noteKeyboard();
    }
    if ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) &&
        event.button.which != SDL_TOUCH_MOUSEID && event.button.button > 0 && event.button.button <= kMouseButtons) {
      noteHostKey(kKeyboardCodes + event.button.button, event.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
      if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
        mGlyphs.noteKeyboard();
      }
    }
    if (event.type == SDL_EVENT_MOUSE_WHEEL && event.wheel.which != SDL_TOUCH_MOUSEID && event.wheel.y != 0.0f) {
      constexpr int kMostNotches = 4;
      Wheel &wheel = mWheel[event.wheel.y > 0.0f ? 0 : 1];
      wheel.notches = std::min(wheel.notches + 1, kMostNotches);
    }
    if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
      mGlyphs.noteGamepad(SDL_GetGamepadTypeForID(event.gbutton.which));
      mTouchPad->noteController();
    }
    if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION &&
        std::abs(static_cast<int>(event.gaxis.value)) > kDeliberateAxis) {
      mGlyphs.noteGamepad(SDL_GetGamepadTypeForID(event.gaxis.which));
      mTouchPad->noteController();
    }
    if (event.type == SDL_EVENT_GAMEPAD_ADDED || event.type == SDL_EVENT_GAMEPAD_REMOVED) {
      mPadsChanged = true;
    }
    if (event.type == SDL_EVENT_MOUSE_MOTION && mMouseLooking && event.motion.which != SDL_TOUCH_MOUSEID) {
      mMouseMotion.x += static_cast<double>(event.motion.xrel);
      mMouseMotion.y += static_cast<double>(event.motion.yrel);
    }
    if (overlay != nullptr) {
      overlay->event(&event);
    }
    if (event.type == SDL_EVENT_QUIT) {
      requestQuit();
    }
  }
  mInjection.afterDrain();
#endif
}

#ifdef PSXPORT_SDL
void psx::input::HostInput::useTouch(const TouchLayout &layout, std::uint32_t shown) {
  mTouchPad->useLayout(layout);
  mTouchPad->showButtons(shown);
  mGlyphs.useTouch(layout, shown);
}
#endif

void psx::input::HostInput::requestQuit() {
  if (mQuitScope == nullptr) {
    exit(0);
  }
  mQuitScope->request();
}

void psx::input::HostInput::followMouseLook(psx::render::RenderWindow &window, bool wanted) {
  const bool captured = window.followMouseCapture(wanted);
  mMouseLooking = wanted && (captured || !window.shown());
  if (!mMouseLooking) {
    mMouseMotion = {};
  }
}

psx::input::MouseMotion psx::input::HostInput::takeMouseMotion() {
  return std::exchange(mMouseMotion, {});
}

#ifdef PSXPORT_SDL

// SDL3 applies key events to its state array only for the focused window, so delivered events are the truth.
void psx::input::HostInput::noteHostKey(int scancode, bool down) {
  if (scancode > 0 && scancode < kHostKeyStates) {
    mKeyDown[scancode] = down;
  }
}

bool psx::input::HostInput::wheelHeld(KeyCode key) const {
  return (key == kWheelUp || key == kWheelDown) && SDL_GetTicks() < mWheel[key - kWheelUp].until;
}

void psx::input::HostInput::turnWheel() {
  constexpr std::uint64_t kHoldMs = 50;
  const std::uint64_t now = SDL_GetTicks();
  for (Wheel &wheel : mWheel) {
    if (wheel.notches > 0 && now >= wheel.until + kHoldMs) {
      --wheel.notches;
      wheel.until = now + kHoldMs;
    }
  }
}

bool psx::input::HostInput::keyDown(int scancode) const {
  if (scancode > 0 && scancode < kHostKeyStates && mKeyDown[scancode]) {
    return true;
  }
  if (scancode >= kKeyboardCodes) {
    return false;
  }
  const bool *keys = SDL_GetKeyboardState(nullptr);
  return keys != nullptr && keys[scancode] != 0;
}

bool psx::input::HostInput::skipKeyDown() const {
  if (!mGameOwnsInput) {
    return false;
  }
  for (const int key : {SDL_SCANCODE_RETURN, SDL_SCANCODE_KP_ENTER, SDL_SCANCODE_SPACE}) {
    if (keyDown(key)) {
      return true;
    }
  }
  return std::ranges::any_of(mGamepads, [](SDL_Gamepad *pad) {
    return pad != nullptr &&
           (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_SOUTH) || SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_EAST) ||
            SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_START));
  });
}

bool psx::input::HostInput::debugKeyDown(int scancode) const {
  return !mKeys.bound(static_cast<KeyCode>(scancode)) && keyDown(scancode);
}

namespace {

// OR one controller's buttons and analog sticks into the active-low PSX mask.
//
// Buttons through the player's KeyMap, the analog triggers thresholded; the d-pad AND the left stick are directions.
// The left stick's directions also go to `stickMask` alone, so a title reading the analog packet can drop them.
//
// Only a deliberate push registers; a resting or stale stick must not hold a direction.
constexpr Sint16 kDirectionalDeflection = 16000;
// A trigger is a button here, down from under half its travel.
constexpr Sint16 kTriggerPressed = 12000;

bool padDown(SDL_Gamepad *gamepad, psx::input::KeyCode code) {
  if (code == psx::input::kPadLeftTrigger || code == psx::input::kPadRightTrigger) {
    return SDL_GetGamepadAxis(gamepad,
                              code == psx::input::kPadLeftTrigger ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER
                                                                  : SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > kTriggerPressed;
  }
  return code >= psx::input::kFirstPadButton &&
         SDL_GetGamepadButton(gamepad, static_cast<SDL_GamepadButton>(code - psx::input::kFirstPadButton));
}

// A stick's push as directions, active low: eight equal sectors, so a diagonal is as wide as a straight push. A
// threshold on each axis alone leaves a round stick's diagonal a few degrees (psxport 0302).
void steer(psx::input::StickAxes stick, std::uint16_t &stickMask) {
  const double length = std::hypot(static_cast<double>(stick.x), static_cast<double>(stick.y));
  if (length <= kDirectionalDeflection) {
    return;
  }
  constexpr double kSinHalfSector = 0.38268343; // sin 22.5
  const double held = length * kSinHalfSector;
  if (stick.y < -held) {
    stickMask &= static_cast<std::uint16_t>(~psx::input::kButtonUp);
  }
  if (stick.x > held) {
    stickMask &= static_cast<std::uint16_t>(~psx::input::kButtonRight);
  }
  if (stick.y > held) {
    stickMask &= static_cast<std::uint16_t>(~psx::input::kButtonDown);
  }
  if (stick.x < -held) {
    stickMask &= static_cast<std::uint16_t>(~psx::input::kButtonLeft);
  }
}

// Two pads on one port: each axis takes the farther-pushed stick.
std::int16_t fartherAxis(std::int16_t held, std::int16_t read) {
  return std::abs(static_cast<int>(read)) > std::abs(static_cast<int>(held)) ? read : held;
}

void applyStick(SDL_Gamepad *gamepad, SDL_GamepadAxis x, SDL_GamepadAxis y, psx::input::StickAxes &stick) {
  stick.x = fartherAxis(stick.x, SDL_GetGamepadAxis(gamepad, x));
  stick.y = fartherAxis(stick.y, SDL_GetGamepadAxis(gamepad, y));
}

void applyGamepad(SDL_Gamepad *gamepad, const psx::input::KeyMap &keys, std::uint16_t &mask, std::uint16_t &stickMask) {
  for (const psx::input::KeyBinding &binding : keys.bindings()) {
    if (std::ranges::any_of(binding.pad, [gamepad](psx::input::KeyCode code) {
          return padDown(gamepad, code);
        })) {
      mask &= static_cast<std::uint16_t>(~binding.button);
    }
  }
  steer({.x = SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTX),
         .y = SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTY)},
        stickMask);
}

} // namespace

bool psx::input::HostInput::codeDown(KeyCode code) const {
  if (code >= kFirstPadButton) {
    return std::ranges::any_of(mGamepads, [code](SDL_Gamepad *gamepad) {
      return gamepad != nullptr && padDown(gamepad, code);
    });
  }
  return code != kNoKey && (keyDown(code) || wheelHeld(code));
}

bool psx::input::HostInput::actionDown(std::string_view id) const {
  const KeyBinding *action = mGameOwnsInput ? mKeys.action(id) : nullptr;
  const auto down = [this](KeyCode code) {
    return codeDown(code);
  };
  return action != nullptr && (std::ranges::any_of(action->keys, down) || std::ranges::any_of(action->pad, down) ||
                               mTouchPad->actionDown(id));
}

std::string
psx::input::HostInput::padButton(std::uint16_t bit, InjectedPress press, int holdFrames, std::uint32_t port) {
  // The controller button that does it now, or where it stands by custom.
  const std::optional<GamepadBinding> binding = gamepadBinding(bit);
  const KeyCode code = mKeys.padFor(bit);
  if (code >= kPadLeftTrigger || (code == kNoKey && binding && binding->button == SDL_GAMEPAD_BUTTON_INVALID)) {
    const SDL_GamepadAxis trigger = code == kNoKey            ? binding->trigger
                                    : code == kPadLeftTrigger ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER
                                                              : SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
    return mInjection.gamepadTrigger(trigger, press, holdFrames, TapClock::PadFrames, port);
  }
  if (code != kNoKey || binding) {
    return mInjection.gamepadButton(code != kNoKey ? static_cast<SDL_GamepadButton>(code - kFirstPadButton)
                                                   : binding->button,
                                    press,
                                    holdFrames,
                                    TapClock::PadFrames,
                                    port);
  }
  return lucent::format("pad: 0x{:04X} is not one PSX button", bit);
}

bool psx::input::HostInput::noPadRequested() {
  if (mNoPad < 0) {
    mNoPad = psx::config::no_host_pads() ? 1 : 0;
  }
  return mNoPad != 0;
}

// Hot-swap: open any newly-connected controller and drop any that vanished, after a gamepad added or removed
// event this owner drained, or when physical pads are admitted or refused. Only instances not already held are opened.
void psx::input::HostInput::rescanControllers(bool shown) {
  if (!mGamepadSubsystem) {
    return;
  }
  // A tool window and PSXPORT_PAD_NOPAD read only the virtual pad, the control channel's.
  const bool physicalPads = shown && !noPadRequested();
  if (!mPadsChanged && physicalPads == mPhysicalPadsScanned) {
    return;
  }
  mPadsChanged = false;
  mPhysicalPadsScanned = physicalPads;
  for (int slot = 0; slot < kMaxGamepads; slot++) {
    if (mGamepads[slot] && (!SDL_GamepadConnected(mGamepads[slot]) ||
                            (!physicalPads && !SDL_IsJoystickVirtual(SDL_GetGamepadID(mGamepads[slot]))))) {
      SDL_CloseGamepad(mGamepads[slot]);
      std::erase(mPortClaims, mGamepadInstance[slot]);
      mGamepads[slot] = nullptr;
      mGamepadInstance[slot] = -1;
    }
  }
  int count = 0;
  SDL_JoystickID *instances = SDL_GetGamepads(&count);
  for (int i = 0; i < count; i++) {
    const SDL_JoystickID instance = instances[i];
    bool held = false;
    for (int slot = 0; slot < kMaxGamepads; slot++) {
      held = held || mGamepadInstance[slot] == static_cast<int>(instance);
    }
    if (held || (!physicalPads && !SDL_IsJoystickVirtual(instance))) {
      continue;
    }
    for (int slot = 0; slot < kMaxGamepads; slot++) {
      if (!mGamepads[slot]) {
        if (SDL_Gamepad *opened = SDL_OpenGamepad(instance)) {
          mGamepads[slot] = opened;
          mGamepadInstance[slot] = static_cast<int>(SDL_GetGamepadID(opened));
          lucent::info("pad", "controller {} opened in slot {}: {}", instance, slot, SDL_GetGamepadName(opened));
          mInjection.afterGamepadOpened(instance);
          mGlyphs.noteGamepad(SDL_GetGamepadType(opened));
        }
        break;
      }
    }
  }
  SDL_free(instances);
}

void psx::input::HostInput::withholdMenuPresses(HostPads &pads, bool gameOwnsInput) {
  for (std::uint32_t port = 0; port < kMaxPadPorts; port++) {
    const auto down = static_cast<std::uint16_t>(~pads.masks[port]);
    if (gameOwnsInput) {
      mMenuPresses[port] = mOverlayHeldInput ? down : static_cast<std::uint16_t>(mMenuPresses[port] & down);
      pads.masks[port] |= mMenuPresses[port];
    }
  }
  mOverlayHeldInput = !gameOwnsInput;
}

psx::input::HostPads psx::input::HostInput::poll(bool shown, PortSharing ports) {
  drainEvents();

  // Debug pause / frame-step / bug-report keys, edge-detected so one keypress is one action, and read
  // from the same host key state as gameplay — which means they keep working while the overlay owns
  // the gameplay keys, and on a window that does not hold focus. Not while the player is TYPING into
  // an overlay text field, though: there a "p" or a "b" is a letter, not a command.
  const RmlOverlay *overlay = liveOverlay();
  const bool typing = (overlay != nullptr && overlay->typingText()) || !mKeys.listening().empty();
  const bool pauseKey = debugKeyDown(SDL_SCANCODE_P);
  const bool stepKey = debugKeyDown(SDL_SCANCODE_PERIOD);
  const bool bugReportKey = debugKeyDown(SDL_SCANCODE_B);
  mPauseRequested = mPauseRequested || (!typing && pauseKey && !mPrevPauseKey);
  mFrameStepRequested = mFrameStepRequested || (!typing && stepKey && !mPrevStepKey);
  mBugReportRequested = mBugReportRequested || (!typing && bugReportKey && !mPrevBugReportKey);
  mPrevPauseKey = pauseKey;
  mPrevStepKey = stepKey;
  mPrevBugReportKey = bugReportKey;

  std::uint16_t mask = kNoButtons;
  turnWheel();

  // While the overlay holds input (its menu open, or a text field typing) the keyboard and the pads are its, so a
  // key or a button that moves the menu does not also move the guest.
  const bool gameOwnsInput = overlay == nullptr || !overlay->holdsInput();
  mGameOwnsInput = gameOwnsInput;
  if (gameOwnsInput) {
    for (const KeyBinding &binding : mKeys.bindings()) {
      if (std::ranges::any_of(binding.keys, [this](KeyCode key) {
            return codeDown(key);
          })) {
        mask &= static_cast<std::uint16_t>(~binding.button);
      }
    }
  }

  // A pad opened this poll has stale state until SDL_UpdateGamepads, and a stale axis reads as a held direction.
  rescanControllers(shown);
  SDL_UpdateGamepads();
  if (gameOwnsInput) {
    mask &= mTouchPad->mask();
  }
  const std::uint16_t keyboardMask = mask;
  HostPads pads;
  pads.masks[0] = mask;
  std::uint16_t stickMasks[kMaxPadPorts] = {kNoButtons, kNoButtons, kNoButtons, kNoButtons};
  if (gameOwnsInput) {
    constexpr float kFull = 32767.0F;
    const touch_ui::Point thumb = mTouchPad->stick();
    pads.leftSticks[0] = {.x = static_cast<std::int16_t>(thumb.x * kFull),
                          .y = static_cast<std::int16_t>(thumb.y * kFull)};
    steer(pads.leftSticks[0], stickMasks[0]);
  }
  for (int slot = 0; slot < kMaxGamepads; slot++) {
    if (!mGamepads[slot]) {
      continue;
    }
    std::uint32_t port = 0;
    if (ports.count > 1) {
      const std::optional<std::uint32_t> virtualPort =
          mInjection.virtualPadPort(static_cast<std::uint32_t>(mGamepadInstance[slot]));
      if (virtualPort) {
        port = *virtualPort;
      } else {
        const std::size_t first = ports.keyboardAlone ? 1 : 0;
        auto claim = std::ranges::find(mPortClaims, mGamepadInstance[slot]);
        if (claim == mPortClaims.end()) {
          std::uint16_t pressed = kNoButtons;
          std::uint16_t steered = kNoButtons;
          applyGamepad(mGamepads[slot], mKeys, pressed, steered);
          if ((pressed & steered) == kNoButtons) {
            continue;
          }
          claim = mPortClaims.insert(mPortClaims.end(), mGamepadInstance[slot]);
          lucent::info("pad",
                       "controller {} takes port {}",
                       mGamepadInstance[slot],
                       std::min<std::size_t>(first + mPortClaims.size(), ports.count));
        }
        port = std::min(static_cast<std::uint32_t>(first + (claim - mPortClaims.begin())), ports.count - 1);
      }
    }
    if (gameOwnsInput) {
      applyGamepad(mGamepads[slot], mKeys, pads.masks[port], stickMasks[port]);
      applyStick(mGamepads[slot], SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, pads.leftSticks[port]);
      applyStick(mGamepads[slot], SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY, pads.rightSticks[port]);
    }
    pads.present[port] = true;
  }
  for (std::uint32_t port = 0; port < kMaxPadPorts; port++) {
    pads.stickDirections[port] = static_cast<std::uint16_t>(~stickMasks[port] & pads.masks[port]);
    pads.masks[port] &= stickMasks[port];
  }
  withholdMenuPresses(pads, gameOwnsInput);
  mask = pads.masks[0];

  // A controller supplying directions while the keyboard supplied none is the one cause of "WASD is
  // dead" that the player cannot see, so it is reported once: a connected or phantom pad (a drifting
  // analog stick in "analog mode") is the input, not the keyboard. Active-low, so a CHANGED direction
  // bit is a cleared one. PSXPORT_PAD_NOPAD=1 is the documented way out when it cannot be unplugged.
  if (!mPadDirsWarned) {
    if ((keyboardMask & psx::input::kButtonDirections) == psx::input::kButtonDirections &&
        (mask & psx::input::kButtonDirections) != psx::input::kButtonDirections) {
      lucent::info("pad",
                   "a game controller is driving DIRECTIONS (host pad mask=0x{:04x}). If WASD seems dead, an analog "
                   "stick / phantom pad is the input. Set PSXPORT_PAD_NOPAD=1 to use the keyboard only.",
                   (unsigned)mask);
      mPadDirsWarned = true;
    }
  }
  return pads;
}

#else // !PSXPORT_SDL

// No host input at all in a build without SDL: there is no window to read and no controller to open,
// so the mask is "nothing pressed" and no debug-key edge can exist.
bool psx::input::HostInput::actionDown(std::string_view) const {
  return false;
}

bool psx::input::HostInput::skipKeyDown() const {
  return false;
}

psx::input::HostPads psx::input::HostInput::poll(bool shown, PortSharing ports) {
  (void)shown;
  (void)ports;
  drainEvents();
  mPauseRequested = false;
  mFrameStepRequested = false;
  mBugReportRequested = false;
  return {};
}

std::string psx::input::HostInput::padButton(std::uint16_t bit, InjectedPress, int, std::uint32_t) {
  return lucent::format("pad: 0x{:04X}: this build has no SDL gamepad", bit);
}

#endif // PSXPORT_SDL

std::string
psx::input::HostInput::padButtons(std::uint16_t bits, InjectedPress press, int holdFrames, std::uint32_t port) {
  std::string reply;
  for (std::uint16_t bit = 1; bit != 0; bit = static_cast<std::uint16_t>(bit << 1)) {
    if ((bits & bit) != 0) {
      reply += reply.empty() ? "" : "; ";
      reply += padButton(bit, press, holdFrames, port);
    }
  }
  return reply.empty() ? std::string("pad: no button named") : reply;
}
