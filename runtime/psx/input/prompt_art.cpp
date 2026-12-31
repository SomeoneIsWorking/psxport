#include "prompt_art.h"

#include "glyph_set.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <string>

#ifdef PSXPORT_SDL
#include <SDL3/SDL_scancode.h>
#endif

namespace psx::input {
namespace {

psx::config::Var<long> cvButtonArt("PSXPORT_BUTTON_ART", 0, psx::config::kSaved);
const psx::config::Registration kRegistration{cvButtonArt};

constexpr std::array<const char *, 3> kArts{"Kenney", "Zacksly", "Outlined"};
constexpr long kZacksly = 1;
constexpr long kOutlined = 2;

const psx::game::TitleIntSetting kSetting{.id = "button_art",
                                          .label = "Button Art",
                                          .unit = "",
                                          .var = &cvButtonArt,
                                          .range = {.min = 0, .max = kOutlined, .step = 1},
                                          .labels = kArts,
                                          .preset = psx::game::presetLeftAlone()};

constexpr PackGlyph kGlyphs[] = {
#include "button_prompts.inc"
};

const PackGlyph *named(std::string_view device, std::string_view picture) {
  const bool zacksly = PromptArt::chosen() == kZacksly && device != "keyboard";
  const std::string name =
      std::string(zacksly ? "zacksly-" : "kenney-") + std::string(device) + "/" + std::string(picture);
  const auto *at = std::ranges::find(kGlyphs, name, &PackGlyph::name);
  return at != std::end(kGlyphs) ? at : nullptr;
}

std::string_view padPicture(KeyCode code) {
  switch (code) {
  case kPadSouth:
    return "face_a";
  case kPadEast:
    return "face_b";
  case kPadWest:
    return "face_x";
  case kPadNorth:
    return "face_y";
  case kPadBack:
    return "view";
  case kPadStart:
    return "menu";
  case kPadLeftStick:
    return "ls";
  case kPadRightStick:
    return "rs";
  case kPadLeftShoulder:
    return "lb";
  case kPadRightShoulder:
    return "rb";
  case kPadLeftTrigger:
    return "lt";
  case kPadRightTrigger:
    return "rt";
  case kPadUp:
    return "dpad_up";
  case kPadDown:
    return "dpad_down";
  case kPadLeft:
    return "dpad_left";
  case kPadRight:
    return "dpad_right";
  default:
    return {};
  }
}

std::string keyPicture(KeyCode code) {
#ifdef PSXPORT_SDL
  if (code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_Z) {
    return std::string("key_") + static_cast<char>('a' + (code - SDL_SCANCODE_A));
  }
  if (code >= SDL_SCANCODE_1 && code <= SDL_SCANCODE_9) {
    return std::string("key_") + static_cast<char>('1' + (code - SDL_SCANCODE_1));
  }
  if (code >= SDL_SCANCODE_F1 && code <= SDL_SCANCODE_F12) {
    return "key_f" + std::to_string(code - SDL_SCANCODE_F1 + 1);
  }
  switch (code) {
  case SDL_SCANCODE_0:
    return "key_0";
  case SDL_SCANCODE_UP:
    return "arrow_up";
  case SDL_SCANCODE_DOWN:
    return "arrow_down";
  case SDL_SCANCODE_LEFT:
    return "arrow_left";
  case SDL_SCANCODE_RIGHT:
    return "arrow_right";
  case SDL_SCANCODE_RETURN:
    return "key_enter";
  case SDL_SCANCODE_ESCAPE:
    return "key_esc";
  case SDL_SCANCODE_BACKSPACE:
    return "key_backspace";
  case SDL_SCANCODE_TAB:
    return "key_tab";
  case SDL_SCANCODE_SPACE:
    return "key_space";
  case SDL_SCANCODE_CAPSLOCK:
    return "key_capslock";
  case SDL_SCANCODE_LSHIFT:
  case SDL_SCANCODE_RSHIFT:
    return "key_shift";
  case SDL_SCANCODE_LCTRL:
  case SDL_SCANCODE_RCTRL:
    return "key_ctrl";
  case SDL_SCANCODE_LALT:
  case SDL_SCANCODE_RALT:
    return "key_alt";
  case SDL_SCANCODE_INSERT:
    return "key_insert";
  case SDL_SCANCODE_DELETE:
    return "key_delete";
  case SDL_SCANCODE_HOME:
    return "key_home";
  case SDL_SCANCODE_END:
    return "key_end";
  case SDL_SCANCODE_PAGEUP:
    return "key_page_up";
  case SDL_SCANCODE_PAGEDOWN:
    return "key_page_down";
  case SDL_SCANCODE_KP_ENTER:
    return "key_numpad_enter";
  case SDL_SCANCODE_KP_PLUS:
    return "key_numpad_plus";
  case SDL_SCANCODE_MINUS:
    return "key_minus";
  case SDL_SCANCODE_EQUALS:
    return "key_equals";
  case SDL_SCANCODE_LEFTBRACKET:
    return "key_bracket_open";
  case SDL_SCANCODE_RIGHTBRACKET:
    return "key_bracket_close";
  case SDL_SCANCODE_BACKSLASH:
    return "key_backslash";
  case SDL_SCANCODE_SEMICOLON:
    return "key_semicolon";
  case SDL_SCANCODE_APOSTROPHE:
    return "key_apostrophe";
  case SDL_SCANCODE_GRAVE:
    return "key_backtick";
  case SDL_SCANCODE_COMMA:
    return "key_comma";
  case SDL_SCANCODE_PERIOD:
    return "key_period";
  case SDL_SCANCODE_SLASH:
    return "key_slash";
  case SDL_SCANCODE_KP_MINUS:
    return "key_minus";
  case SDL_SCANCODE_LGUI:
  case SDL_SCANCODE_RGUI:
    return "key_win";
  case SDL_SCANCODE_PRINTSCREEN:
    return "key_printscreen";
  case SDL_SCANCODE_PAUSE:
    return "key_pause";
  case SDL_SCANCODE_SCROLLLOCK:
    return "key_scroll_lock";
  case kMouseLeft:
    return "mouse_left";
  case kMouseMiddle:
    return "mouse_middle";
  case kMouseRight:
    return "mouse_right";
  case kMouseRight + 1:
    return "mouse_back";
  case kMouseRight + 2:
    return "mouse_forward";
  case kWheelUp:
    return "mouse_wheel_up";
  case kWheelDown:
    return "mouse_wheel_down";
  default:
    return {};
  }
#else
  (void)code;
  return {};
#endif
}

} // namespace

const PackGlyph *packGlyph(PadFamily family, KeyCode code) {
  if (PromptArt::chosen() == kOutlined) {
    return nullptr;
  }
  switch (family) {
  case PadFamily::Keyboard:
    return named("keyboard", keyPicture(code));
  case PadFamily::Xbox:
    return named("xbox", padPicture(code));
  case PadFamily::PlayStation:
    return named("playstation", padPicture(code));
  case PadFamily::Nintendo:
    return named("nintendo", padPicture(code));
  case PadFamily::Touch:
    break;
  }
  return nullptr;
}

const PackGlyph *packGlyphAt(char32_t codepoint) {
  const auto *at = std::ranges::find(kGlyphs, codepoint, &PackGlyph::codepoint);
  return at != std::end(kGlyphs) ? at : nullptr;
}

long PromptArt::chosen() {
  return kSetting.range.clamp(cvButtonArt.get());
}

const psx::game::TitleIntSetting &PromptArt::setting() {
  return kSetting;
}

} // namespace psx::input
