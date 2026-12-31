// glyph_set.cpp — psx::input::GlyphSet: the active pad family and each PSX button's PromptFont glyph.
#include "glyph_set.h"
#include "host_input.h"

#include <lucent/log.h>

#include <array>
#include <cctype>

#ifdef PSXPORT_SDL
#include "input_binding.h"

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_scancode.h>
#endif

#include <optional>
#include <string>

namespace psx::input {
namespace {

#ifdef PSXPORT_SDL

// PromptFont's glyphs for the controls a family names in its own way.
struct FamilyGlyphs {
  PadFamily family;
  char32_t l1, r1, l2, r2, start, select;
};
constexpr FamilyGlyphs kXbox{.family = PadFamily::Xbox,
                             .l1 = 0x2198,
                             .r1 = 0x2199,
                             .l2 = 0x2196,
                             .r2 = 0x2197,
                             .start = 0x21FB,
                             .select = 0x21FA};
constexpr FamilyGlyphs kPlayStation3{.family = PadFamily::PlayStation,
                                     .l1 = 0x21B0,
                                     .r1 = 0x21B1,
                                     .l2 = 0x21B2,
                                     .r2 = 0x21B3,
                                     .start = 0x21F8,
                                     .select = 0x21F7};
constexpr FamilyGlyphs kPlayStation4{.family = PadFamily::PlayStation,
                                     .l1 = 0x21B0,
                                     .r1 = 0x21B1,
                                     .l2 = 0x21B2,
                                     .r2 = 0x21B3,
                                     .start = 0x21E8,
                                     .select = 0x21E6};
constexpr FamilyGlyphs kPlayStation5{.family = PadFamily::PlayStation,
                                     .l1 = 0x21B0,
                                     .r1 = 0x21B1,
                                     .l2 = 0x21B2,
                                     .r2 = 0x21B3,
                                     .start = 0x2208,
                                     .select = 0x2206};
constexpr FamilyGlyphs kNintendo{.family = PadFamily::Nintendo,
                                 .l1 = 0x219C,
                                 .r1 = 0x219D,
                                 .l2 = 0x219A,
                                 .r2 = 0x219B,
                                 .start = 0x21FE,
                                 .select = 0x21FD};

const FamilyGlyphs &familyGlyphs(SDL_GamepadType type) {
  switch (type) {
  case SDL_GAMEPAD_TYPE_PS3:
    return kPlayStation3;
  case SDL_GAMEPAD_TYPE_PS4:
    return kPlayStation4;
  case SDL_GAMEPAD_TYPE_PS5:
    return kPlayStation5;
  case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
  case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
  case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
  case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
    return kNintendo;
  default:
    return kXbox;
  }
}

// The face button's printed label, which SDL knows per pad type.
std::optional<char32_t> faceGlyph(SDL_GamepadType type, SDL_GamepadButton button) {
  switch (SDL_GetGamepadButtonLabelForType(type, button)) {
  case SDL_GAMEPAD_BUTTON_LABEL_A:
    return 0x21D3;
  case SDL_GAMEPAD_BUTTON_LABEL_B:
    return 0x21D2;
  case SDL_GAMEPAD_BUTTON_LABEL_X:
    return 0x21D0;
  case SDL_GAMEPAD_BUTTON_LABEL_Y:
    return 0x21D1;
  case SDL_GAMEPAD_BUTTON_LABEL_CROSS:
    return 0x21E3;
  case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE:
    return 0x21E2;
  case SDL_GAMEPAD_BUTTON_LABEL_SQUARE:
    return 0x21E0;
  case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE:
    return 0x21E1;
  default:
    return std::nullopt;
  }
}

SDL_GamepadButton padButton(KeyCode code) {
  return code >= kFirstPadButton && code < kPadLeftTrigger ? static_cast<SDL_GamepadButton>(code - kFirstPadButton)
                                                           : SDL_GAMEPAD_BUTTON_INVALID;
}

std::optional<char32_t> gamepadGlyph(SDL_GamepadType type, KeyCode code) {
  const FamilyGlyphs &glyphs = familyGlyphs(type);
  if (code == kPadLeftTrigger || code == kPadRightTrigger) {
    return code == kPadLeftTrigger ? glyphs.l2 : glyphs.r2;
  }
  const SDL_GamepadButton button = padButton(code);
  switch (button) {
  case SDL_GAMEPAD_BUTTON_SOUTH:
  case SDL_GAMEPAD_BUTTON_EAST:
  case SDL_GAMEPAD_BUTTON_WEST:
  case SDL_GAMEPAD_BUTTON_NORTH:
    return faceGlyph(type, button);
  case SDL_GAMEPAD_BUTTON_DPAD_UP:
    return 0x219F;
  case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
    return 0x21A0;
  case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
    return 0x21A1;
  case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
    return 0x219E;
  case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
    return glyphs.l1;
  case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
    return glyphs.r1;
  case SDL_GAMEPAD_BUTTON_START:
    return glyphs.start;
  case SDL_GAMEPAD_BUTTON_BACK:
    return glyphs.select;
  case SDL_GAMEPAD_BUTTON_LEFT_STICK:
    return 0x21BA;
  case SDL_GAMEPAD_BUTTON_RIGHT_STICK:
    return 0x21BB;
  default:
    return std::nullopt;
  }
}

std::optional<FaceColour> xboxFaceColour(SDL_GamepadType type, KeyCode code) {
  switch (SDL_GetGamepadButtonLabelForType(type, padButton(code))) {
  case SDL_GAMEPAD_BUTTON_LABEL_A:
    return kXboxA;
  case SDL_GAMEPAD_BUTTON_LABEL_B:
    return kXboxB;
  case SDL_GAMEPAD_BUTTON_LABEL_X:
    return kXboxX;
  case SDL_GAMEPAD_BUTTON_LABEL_Y:
    return kXboxY;
  default:
    return std::nullopt;
  }
}

// Where a PSX button stands on a controller nobody changed.
KeyCode standardPad(std::uint16_t button) {
  const std::optional<GamepadBinding> binding = gamepadBinding(button);
  if (!binding) {
    return kNoKey;
  }
  if (binding->button != SDL_GAMEPAD_BUTTON_INVALID) {
    return static_cast<KeyCode>(kFirstPadButton + binding->button);
  }
  return binding->trigger == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? kPadLeftTrigger : kPadRightTrigger;
}
// The buttons no touch control presses keep the PlayStation's pictures and names.
constexpr SDL_GamepadType kTouchFallback = SDL_GAMEPAD_TYPE_PS4;

// The glyph of a touch button: private use, one a place in the layout.
constexpr char32_t kTouchGlyphs = 0xF1000;

// The glyph of a key PromptFont has no picture for: private use, one a KeyCode. A prompt letters its cap from keyLabel.
constexpr char32_t kKeyGlyphs = 0xF0000;

std::optional<char32_t> keyGlyph(SDL_Scancode key) {
  if (key >= SDL_SCANCODE_A && key <= SDL_SCANCODE_Z) {
    return 0xFF21 + static_cast<char32_t>(key - SDL_SCANCODE_A);
  }
  if (key >= SDL_SCANCODE_1 && key <= SDL_SCANCODE_9) {
    return 0xFF11 + static_cast<char32_t>(key - SDL_SCANCODE_1);
  }
  switch (key) {
  case SDL_SCANCODE_UP:
    return 0x23F6;
  case SDL_SCANCODE_RIGHT:
    return 0x23F5;
  case SDL_SCANCODE_DOWN:
    return 0x23F7;
  case SDL_SCANCODE_LEFT:
    return 0x23F4;
  case SDL_SCANCODE_RETURN:
    return 0x242E;
  case SDL_SCANCODE_RSHIFT:
    return 0x2450;
  default:
    return kKeyGlyphs + static_cast<char32_t>(key);
  }
}

// The lettering of a key PromptFont has no picture for, as a keycap prints it. A US layout's signs.
std::u32string_view otherKeyLabel(KeyCode key) {
  constexpr std::array<std::u32string_view, 12> kFunctionKeys{
      U"F1", U"F2", U"F3", U"F4", U"F5", U"F6", U"F7", U"F8", U"F9", U"F10", U"F11", U"F12"};
  constexpr std::array<std::u32string_view, kKeyCodes - kFirstMouseButton> kMouse{
      U"LMB", U"MMB", U"RMB", U"M4", U"M5", U"Wheel", U"Wheel"};
  constexpr std::array<std::u32string_view, 10> kPadDigits{
      U"N1", U"N2", U"N3", U"N4", U"N5", U"N6", U"N7", U"N8", U"N9", U"N0"};
  if (key >= kFirstMouseButton && key < kKeyCodes) {
    return kMouse[key - kFirstMouseButton];
  }
  if (key >= SDL_SCANCODE_F1 && key <= SDL_SCANCODE_F12) {
    return kFunctionKeys[key - SDL_SCANCODE_F1];
  }
  if (key >= SDL_SCANCODE_KP_1 && key <= SDL_SCANCODE_KP_0) {
    return kPadDigits[key - SDL_SCANCODE_KP_1];
  }
  switch (key) {
  case SDL_SCANCODE_SPACE:
    return U"Space";
  case SDL_SCANCODE_ESCAPE:
    return U"Esc";
  case SDL_SCANCODE_BACKSPACE:
    return U"Back";
  case SDL_SCANCODE_TAB:
    return U"Tab";
  case SDL_SCANCODE_CAPSLOCK:
    return U"Caps";
  case SDL_SCANCODE_LSHIFT:
    return U"Shift";
  case SDL_SCANCODE_LCTRL:
  case SDL_SCANCODE_RCTRL:
    return U"Ctrl";
  case SDL_SCANCODE_LALT:
  case SDL_SCANCODE_RALT:
    return U"Alt";
  case SDL_SCANCODE_INSERT:
    return U"Ins";
  case SDL_SCANCODE_DELETE:
    return U"Del";
  case SDL_SCANCODE_HOME:
    return U"Home";
  case SDL_SCANCODE_END:
    return U"End";
  case SDL_SCANCODE_PAGEUP:
    return U"PgUp";
  case SDL_SCANCODE_PAGEDOWN:
    return U"PgDn";
  case SDL_SCANCODE_KP_ENTER:
    return U"Enter";
  case SDL_SCANCODE_0:
    return U"0";
  case SDL_SCANCODE_MINUS:
  case SDL_SCANCODE_KP_MINUS:
    return U"-";
  case SDL_SCANCODE_EQUALS:
    return U"=";
  case SDL_SCANCODE_KP_PLUS:
    return U"+";
  case SDL_SCANCODE_LEFTBRACKET:
    return U"[";
  case SDL_SCANCODE_RIGHTBRACKET:
    return U"]";
  case SDL_SCANCODE_BACKSLASH:
    return U"\\";
  case SDL_SCANCODE_SEMICOLON:
    return U";";
  case SDL_SCANCODE_APOSTROPHE:
    return U"'";
  case SDL_SCANCODE_GRAVE:
    return U"`";
  case SDL_SCANCODE_COMMA:
    return U",";
  case SDL_SCANCODE_PERIOD:
    return U".";
  case SDL_SCANCODE_SLASH:
    return U"/";
  default:
    return U"?";
  }
}

// A controller button by the name printed on a pad of `type`.
std::string padNameOn(SDL_GamepadType type, KeyCode code) {
  if (const std::optional<char32_t> glyph = gamepadGlyph(type, code)) {
    switch (*glyph) {
    case 0x21E3:
      return "Cross";
    case 0x21E2:
      return "Circle";
    case 0x21E0:
      return "Square";
    case 0x21E1:
      return "Triangle";
    default:
      break;
    }
    if (const PadLabel label = GlyphSet::padLabel(*glyph); label.shape != PadShape::None) {
      return {label.text.begin(), label.text.end()}; // plain letters
    }
  }
  const bool playStation = familyGlyphs(type).family == PadFamily::PlayStation;
  const bool nintendo = familyGlyphs(type).family == PadFamily::Nintendo;
  switch (padButton(code)) {
  case SDL_GAMEPAD_BUTTON_BACK:
    return nintendo ? "Minus" : playStation ? "Select" : "View";
  case SDL_GAMEPAD_BUTTON_START:
    return nintendo ? "Plus" : playStation ? "Start" : "Menu";
  case SDL_GAMEPAD_BUTTON_LEFT_STICK:
    return "Left Stick Press";
  case SDL_GAMEPAD_BUTTON_RIGHT_STICK:
    return "Right Stick Press";
  case SDL_GAMEPAD_BUTTON_DPAD_UP:
    return "D-Pad Up";
  case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
    return "D-Pad Down";
  case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
    return "D-Pad Left";
  case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
    return "D-Pad Right";
  case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1:
    return "Back Right 1";
  case SDL_GAMEPAD_BUTTON_LEFT_PADDLE1:
    return "Back Left 1";
  case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2:
    return "Back Right 2";
  case SDL_GAMEPAD_BUTTON_LEFT_PADDLE2:
    return "Back Left 2";
  case SDL_GAMEPAD_BUTTON_TOUCHPAD:
    return "Touchpad";
  default:
    break;
  }
  return "Button " + std::to_string(code - kFirstPadButton + 1);
}

#endif

} // namespace

std::string_view padFamilyName(PadFamily family) {
  switch (family) {
  case PadFamily::Keyboard:
    return "keyboard";
  case PadFamily::Xbox:
    return "xbox";
  case PadFamily::PlayStation:
    return "playstation";
  case PadFamily::Nintendo:
    return "nintendo";
  case PadFamily::Touch:
    return "touch";
  }
  return "keyboard";
}

char32_t GlyphSet::glyph(std::uint16_t button) const {
#ifdef PSXPORT_SDL
  if (family_ == PadFamily::Keyboard) {
    const KeyCode key = keys_.keyFor(button);
    return key == kNoKey ? kNoGlyph : keyShown(key);
  }
  if (family_ == PadFamily::Touch) {
    if (const std::optional<std::size_t> place = touchPlace(button)) {
      return kTouchGlyphs + static_cast<char32_t>(*place);
    }
    return padShown(kTouchFallback, standardPad(button));
  }
  return padShown(sdlType_, keys_.padFor(button));
#else
  (void)button;
  return kNoGlyph;
#endif
}

bool GlyphSet::ownPicture(std::uint16_t button) const {
#ifdef PSXPORT_SDL
  return family_ == PadFamily::PlayStation && keys_.padFor(button) == standardPad(button);
#else
  (void)button;
  return false;
#endif
}

char32_t GlyphSet::menuGlyph(std::uint16_t button) const {
#ifdef PSXPORT_SDL
  if (button != kButtonCross && button != kButtonCircle) {
    return glyph(button);
  }
  const bool confirm = button == kButtonCross;
  if (family_ == PadFamily::Touch) {
    return padShown(kTouchFallback, confirm ? kPadSouth : kPadEast);
  }
  if (family_ == PadFamily::Keyboard) {
    return keyShown(confirm ? SDL_SCANCODE_RETURN : SDL_SCANCODE_ESCAPE);
  }
  return padShown(sdlType_, confirm ? kPadSouth : kPadEast);
#else
  return glyph(button);
#endif
}

std::u32string_view GlyphSet::keyLabel(char32_t glyph) {
  constexpr std::u32string_view kLetters = U"ABCDEFGHIJKLMNOPQRSTUVWXYZ";
  constexpr std::u32string_view kDigits = U"123456789";
  if (glyph >= 0xFF21 && glyph < 0xFF21 + kLetters.size()) {
    return kLetters.substr(glyph - 0xFF21, 1);
  }
  if (glyph >= 0xFF11 && glyph < 0xFF11 + kDigits.size()) {
    return kDigits.substr(glyph - 0xFF11, 1);
  }
  switch (glyph) {
  case 0x23F4:
    return U"\u2190";
  case 0x23F5:
    return U"\u2192";
  case 0x23F6:
    return U"\u2191";
  case 0x23F7:
    return U"\u2193";
  case 0x242E:
    return U"Enter";
  case 0x2450:
    return U"Shift";
  default:
#ifdef PSXPORT_SDL
    if (glyph >= kKeyGlyphs && glyph < kKeyGlyphs + kKeyCodes) {
      return otherKeyLabel(static_cast<KeyCode>(glyph - kKeyGlyphs));
    }
#endif
    return {};
  }
}

PadLabel GlyphSet::padLabel(char32_t glyph) {
  switch (glyph) {
  case 0x21D3:
    return {.shape = PadShape::Disc, .text = U"A"};
  case 0x21D2:
    return {.shape = PadShape::Disc, .text = U"B"};
  case 0x21D0:
    return {.shape = PadShape::Disc, .text = U"X"};
  case 0x21D1:
    return {.shape = PadShape::Disc, .text = U"Y"};
  case 0x2198:
    return {.shape = PadShape::Bumper, .text = U"LB"};
  case 0x2199:
    return {.shape = PadShape::Bumper, .text = U"RB"};
  case 0x2196:
    return {.shape = PadShape::Trigger, .text = U"LT"};
  case 0x2197:
    return {.shape = PadShape::Trigger, .text = U"RT"};
  case 0x21B0:
    return {.shape = PadShape::Bumper, .text = U"L1"};
  case 0x21B1:
    return {.shape = PadShape::Bumper, .text = U"R1"};
  case 0x21B2:
    return {.shape = PadShape::Trigger, .text = U"L2"};
  case 0x21B3:
    return {.shape = PadShape::Trigger, .text = U"R2"};
  case 0x219C:
    return {.shape = PadShape::Bumper, .text = U"L"};
  case 0x219D:
    return {.shape = PadShape::Bumper, .text = U"R"};
  case 0x219A:
    return {.shape = PadShape::Trigger, .text = U"ZL"};
  case 0x219B:
    return {.shape = PadShape::Trigger, .text = U"ZR"};
  default:
    return {};
  }
}

char32_t GlyphSet::keyShown(KeyCode key) {
#ifdef PSXPORT_SDL
  const PackGlyph *picture = packGlyph(PadFamily::Keyboard, key);
  return picture != nullptr ? picture->codepoint : keyGlyph(static_cast<SDL_Scancode>(key)).value_or(kNoGlyph);
#else
  (void)key;
  return kNoGlyph;
#endif
}

char32_t GlyphSet::padShown(int sdlType, KeyCode code) {
#ifdef PSXPORT_SDL
  const auto type = static_cast<SDL_GamepadType>(sdlType);
  const PackGlyph *picture = packGlyph(familyGlyphs(type).family, code);
  return picture != nullptr ? picture->codepoint : gamepadGlyph(type, code).value_or(kNoGlyph);
#else
  (void)sdlType;
  (void)code;
  return kNoGlyph;
#endif
}

std::optional<FaceColour> GlyphSet::faceColour(std::uint16_t button) const {
#ifdef PSXPORT_SDL
  if (const PackGlyph *picture = packGlyphAt(glyph(button))) {
    if (!picture->coloured()) {
      return std::nullopt;
    }
    return FaceColour{.red = static_cast<std::uint8_t>(picture->colour >> 16U),
                      .green = static_cast<std::uint8_t>(picture->colour >> 8U),
                      .blue = static_cast<std::uint8_t>(picture->colour)};
  }
  if (family_ == PadFamily::Xbox) {
    return xboxFaceColour(static_cast<SDL_GamepadType>(sdlType_), keys_.padFor(button));
  }
#else
  (void)button;
#endif
  return std::nullopt;
}

std::string GlyphSet::padName(KeyCode code) const {
#ifdef PSXPORT_SDL
  return padNameOn(static_cast<SDL_GamepadType>(sdlType_), code);
#else
  return "Button " + std::to_string(code - kFirstPadButton + 1);
#endif
}

std::optional<std::size_t> GlyphSet::touchPlace(std::uint16_t button) const {
  std::optional<std::size_t> best;
  int bestRank = -1;
  for (std::size_t place = 0; button != 0 && place < touch_.buttons.size(); ++place) {
    const TouchButton &touch = touch_.buttons[place];
    if ((touch.button & button) != button) {
      continue;
    }
    const bool shown = (touchShown_ >> place & 1U) != 0U;
    const int rank = (shown ? 4 : 0) + (touch.spare ? 0 : 2) + (touch.button == button ? 1 : 0);
    if (rank > bestRank) {
      best = place;
      bestRank = rank;
    }
  }
  return best;
}

std::string_view GlyphSet::touchIcon(char32_t glyph) const {
#ifdef PSXPORT_SDL
  if (glyph >= kTouchGlyphs && glyph < kTouchGlyphs + touch_.buttons.size()) {
    return touch_.buttons[glyph - kTouchGlyphs].icon;
  }
#else
  (void)glyph;
#endif
  return {};
}

std::string GlyphSet::controlName(std::uint16_t button) const {
  if (family_ == PadFamily::Keyboard) {
    return KeyMap::describe({.keys = {keys_.keyFor(button)}});
  }
#ifdef PSXPORT_SDL
  if (family_ == PadFamily::Touch) {
    const std::optional<std::size_t> place = touchPlace(button);
    if (!place) {
      const KeyCode code = standardPad(button);
      return code == kNoKey ? std::string() : padNameOn(kTouchFallback, code);
    }
    // Its settings name without the title's mark: "c3_slide_boost" is "Slide Boost".
    std::string_view id = touch_.buttons[*place].id;
    if (id.size() > 3 && id[2] == '_' && std::isdigit(static_cast<unsigned char>(id[1])) != 0) {
      id.remove_prefix(3);
    }
    std::string name;
    for (const char letter : id) {
      const bool first = name.empty() || name.back() == ' ';
      name += letter == '_' ? ' '
              : first       ? static_cast<char>(std::toupper(static_cast<unsigned char>(letter)))
                            : letter;
    }
    return name;
  }
#endif
  const KeyCode code = keys_.padFor(button);
  return code == kNoKey ? std::string() : padName(code);
}

void GlyphSet::noteTouch() {
  setFamily(PadFamily::Touch, sdlType_);
}

void GlyphSet::useTouch(const TouchLayout &layout, std::uint32_t shown) {
  if (layout.buttons.data() == touch_.buttons.data() && shown == touchShown_) {
    return;
  }
  touch_ = layout;
  touchShown_ = shown;
  if (family_ == PadFamily::Touch) {
    ++generation_;
  }
}

void GlyphSet::noteKeyboard() {
  setFamily(PadFamily::Keyboard, sdlType_);
}

void GlyphSet::noteGamepad(int sdlType) {
#ifdef PSXPORT_SDL
  setFamily(familyGlyphs(static_cast<SDL_GamepadType>(sdlType)).family, sdlType);
#else
  (void)sdlType;
#endif
}

void GlyphSet::setFamily(PadFamily family, int sdlType) {
  if (family == family_ && sdlType == sdlType_) {
    return;
  }
  family_ = family;
  sdlType_ = sdlType;
  ++generation_;
  lucent::info("input", "button prompts show the {} glyphs", padFamilyName(family));
}

} // namespace psx::input
