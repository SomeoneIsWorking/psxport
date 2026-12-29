#include "key_map.h"

#include "config.h"
#include "config_vars.h"
#include "game_speed.h"
#include "host_input.h"
#include "quick_save.h"

#ifdef PSXPORT_SDL
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_scancode.h>
#endif

#include <lucent/log.h>

#include <algorithm>
#include <charconv>
#include <optional>
#include <span>
#include <vector>

namespace psx::input {
namespace {

using psx::config::Layer;

// The player's keys, "action:code,code action:code ..."; empty while the title's layout stands.
psx::config::Var<std::string> cv_keys("keys", "", {lucent::cvar::Persistence::Saved, "PSXPORT_KEYS"});
const psx::config::Registration kRegistration{cv_keys};

#ifdef PSXPORT_SDL
static_assert(static_cast<int>(SDL_SCANCODE_COUNT) == static_cast<int>(kKeyboardCodes));
static_assert(static_cast<int>(SDL_GAMEPAD_BUTTON_COUNT) == static_cast<int>(kPadButtons));
static_assert(SDL_GAMEPAD_BUTTON_SOUTH == 0 && SDL_GAMEPAD_BUTTON_START == kPadStart - kFirstPadButton &&
              SDL_GAMEPAD_BUTTON_DPAD_RIGHT == kPadRight - kFirstPadButton);

constexpr std::array kFrameworkLayout{
    KeyBinding{"up", "Up", kButtonUp, {SDL_SCANCODE_UP, SDL_SCANCODE_W}, {kPadUp}},
    KeyBinding{"down", "Down", kButtonDown, {SDL_SCANCODE_DOWN, SDL_SCANCODE_S}, {kPadDown}},
    KeyBinding{"left", "Left", kButtonLeft, {SDL_SCANCODE_LEFT, SDL_SCANCODE_A}, {kPadLeft}},
    KeyBinding{"right", "Right", kButtonRight, {SDL_SCANCODE_RIGHT, SDL_SCANCODE_D}, {kPadRight}},
    KeyBinding{"cross", nullptr, kButtonCross, {SDL_SCANCODE_K, SDL_SCANCODE_SPACE}, {kPadSouth}},
    KeyBinding{"circle", nullptr, kButtonCircle, {SDL_SCANCODE_L, SDL_SCANCODE_BACKSPACE}, {kPadEast}},
    KeyBinding{"square", nullptr, kButtonSquare, {SDL_SCANCODE_J}, {kPadWest}},
    KeyBinding{"triangle", nullptr, kButtonTriangle, {SDL_SCANCODE_I}, {kPadNorth}},
    KeyBinding{"l1", nullptr, kButtonL1, {SDL_SCANCODE_Q}, {kPadLeftShoulder}},
    KeyBinding{"r1", nullptr, kButtonR1, {SDL_SCANCODE_E}, {kPadRightShoulder}},
    KeyBinding{"l2", nullptr, kButtonL2, {SDL_SCANCODE_1}, {kPadLeftTrigger}},
    KeyBinding{"r2", nullptr, kButtonR2, {SDL_SCANCODE_3}, {kPadRightTrigger}},
    KeyBinding{"l3", nullptr, kButtonL3, {}, {kPadLeftStick}},
    KeyBinding{"r3", nullptr, kButtonR3, {}, {kPadRightStick}},
    KeyBinding{"start", nullptr, kButtonStart, {SDL_SCANCODE_RETURN, SDL_SCANCODE_KP_ENTER}, {kPadStart}},
    KeyBinding{"select", nullptr, kButtonSelect, {SDL_SCANCODE_RSHIFT}, {kPadBack}},
    // The grave accent where the game has Tab. No controller button: a stick is pressed by accident in play.
    KeyBinding{psx::frame::kSpeedUpAction, "Speed Up", 0, {SDL_SCANCODE_TAB, SDL_SCANCODE_GRAVE}, {}},
    KeyBinding{psx::state::kQuickSaveAction, "Quick Save", 0, {SDL_SCANCODE_F5}, {}},
    KeyBinding{psx::state::kQuickLoadAction, "Quick Load", 0, {SDL_SCANCODE_F9}, {}},
};
#else
constexpr std::array<KeyBinding, 0> kFrameworkLayout{};
#endif

KeyBinding *find(std::vector<KeyBinding> &bindings, std::string_view id) {
  const auto at = std::ranges::find_if(bindings, [id](const KeyBinding &binding) {
    return id == binding.id;
  });
  return at == bindings.end() ? nullptr : &*at;
}

// Takes `key` from the action that has it; its other keys move up.
void unbind(std::span<KeyBinding> bindings, KeyCode key) {
  for (KeyBinding &binding : bindings) {
    std::fill(std::ranges::remove(binding.keys, key).begin(), binding.keys.end(), kNoKey);
    std::fill(std::ranges::remove(binding.pad, key).begin(), binding.pad.end(), kNoKey);
  }
}

// Gives `binding` one more key or controller button, while it has room.
void addKey(KeyBinding &binding, KeyCode key) {
  const auto put = [key](auto &codes) {
    if (const auto free = std::ranges::find(codes, kNoKey); free != codes.end()) {
      *free = key;
    }
  };
  if (key >= kFirstPadButton) {
    put(binding.pad);
  } else {
    put(binding.keys);
  }
}

// Reads one number off the front of `text`, and the separator after it.
std::optional<unsigned> number(std::string_view &text) {
  unsigned value = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  if (error != std::errc()) {
    return std::nullopt;
  }
  text.remove_prefix(static_cast<std::size_t>(end - text.data()));
  return value;
}

} // namespace

KeyMap::KeyMap() : defaults_(kFrameworkLayout.begin(), kFrameworkLayout.end()) {
  bindings_ = defaults_;
}

void KeyMap::useLayout(KeyLayout title, bool quickSaves) {
  if (generation_ != 0 && title.data() == title_) {
    return;
  }
  title_ = title.data();
  defaults_.assign(kFrameworkLayout.begin(), kFrameworkLayout.end());
  if (!quickSaves) {
    std::erase_if(defaults_, [](const KeyBinding &binding) {
      return psx::state::QuickSave::requestFor(binding.id) != psx::state::QuickSave::Request::None;
    });
  }
  // The framework's actions give way: to the title's for the same button, and a key the title uses.
  std::vector<KeyBinding> own(title.begin(), title.end());
  for (KeyBinding &action : own) {
    std::erase_if(defaults_, [&action](const KeyBinding &binding) {
      return binding.button != 0 && binding.button == action.button;
    });
    for (const KeyCode key : action.keys) {
      if (key != kNoKey) {
        unbind(defaults_, key);
      }
    }
    for (const KeyCode key : action.pad) {
      if (key != kNoKey) {
        unbind(defaults_, key);
      }
    }
  }
  // Moving stays the list's first rows.
  const auto after = std::ranges::find_if(defaults_, [](const KeyBinding &binding) {
    return (binding.button & kButtonDirections) == 0;
  });
  defaults_.insert(after, own.begin(), own.end());
  rebuild();
}

void KeyMap::rebuild() {
  bindings_ = defaults_;
  std::vector<KeyCode> chosen;
  std::vector<const KeyBinding *> named;
  const std::string saved = cv_keys.get();
  std::string_view text = saved;
  while (!text.empty()) {
    std::string_view entry = text.substr(0, text.find(' '));
    text.remove_prefix(std::min(entry.size() + 1, text.size()));
    const std::size_t colon = std::min(entry.find(':'), entry.size());
    KeyBinding *binding = find(bindings_, entry.substr(0, colon));
    entry.remove_prefix(colon);
    if (binding == nullptr) {
      continue;
    }
    named.push_back(binding);
    binding->keys = {};
    binding->pad = {};
    while (!entry.empty()) {
      entry.remove_prefix(1);
      const std::optional<unsigned> code = number(entry);
      if (!code || *code >= kInputCodes) {
        break;
      }
      addKey(*binding, static_cast<KeyCode>(*code));
      chosen.push_back(static_cast<KeyCode>(*code));
    }
  }
  // An action the player's list does not name is newer than the list: its own keys give way to the player's.
  for (KeyBinding &binding : bindings_) {
    if (std::ranges::find(named, &binding) == named.end()) {
      for (const KeyCode key : chosen) {
        unbind(std::span(&binding, 1), key);
      }
    }
  }
  ++generation_;
}

KeyCode KeyMap::keyFor(std::uint16_t button) const {
  const auto at = std::ranges::find_if(bindings_, [button](const KeyBinding &binding) {
    return binding.button == button && binding.keys.front() != kNoKey;
  });
  return at == bindings_.end() ? kNoKey : at->keys.front();
}

KeyCode KeyMap::padFor(std::uint16_t button) const {
  const auto at = std::ranges::find_if(bindings_, [button](const KeyBinding &binding) {
    return binding.button == button && binding.pad.front() != kNoKey;
  });
  return at == bindings_.end() ? kNoKey : at->pad.front();
}

const KeyBinding *KeyMap::action(std::string_view id) const {
  const auto at = std::ranges::find_if(bindings_, [id](const KeyBinding &binding) {
    return id == binding.id;
  });
  return at == bindings_.end() ? nullptr : &*at;
}

const KeyBinding *KeyMap::holder(KeyCode key) const {
  const auto at = std::ranges::find_if(bindings_, [key](const KeyBinding &binding) {
    return std::ranges::find(binding.keys, key) != binding.keys.end() ||
           std::ranges::find(binding.pad, key) != binding.pad.end();
  });
  return key == kNoKey || at == bindings_.end() ? nullptr : &*at;
}

bool KeyMap::bound(KeyCode key) const {
  return holder(key) != nullptr;
}

std::uint16_t KeyMap::buttonOf(KeyCode key) const {
  const KeyBinding *binding = holder(key);
  return binding != nullptr ? binding->button : std::uint16_t{0};
}

void KeyMap::take(KeyCode key) {
  KeyBinding *binding = find(bindings_, listening_);
  listening_.clear();
  if (binding == nullptr || key == kNoKey || key >= kInputCodes) {
    return;
  }
  const KeyBinding *const held = holder(key);
  const std::ptrdiff_t from = held != nullptr && held != binding ? held - bindings_.data() : -1;
  const bool pad = key >= kFirstPadButton;
  const KeyBinding before = *binding;
  unbind(bindings_, key);
  if (pad) {
    binding->pad = {};
  } else {
    binding->keys = {};
  }
  addKey(*binding, key);
  // An action that lost its only key takes the ones this action had: nothing the player can do is left without one.
  if (from >= 0) {
    KeyBinding &other = bindings_[static_cast<std::size_t>(from)];
    if (pad && other.pad.front() == kNoKey) {
      other.pad = before.pad;
    } else if (!pad && other.keys.front() == kNoKey) {
      other.keys = before.keys;
    }
  }
  // The actions this title lacks are another title's of the same product; its choice stays.
  std::string saved;
  const std::string saidBefore = cv_keys.get();
  for (std::string_view text = saidBefore; !text.empty();) {
    const std::string_view entry = text.substr(0, text.find(' '));
    text.remove_prefix(std::min(entry.size() + 1, text.size()));
    if (find(bindings_, entry.substr(0, entry.find(':'))) == nullptr) {
      saved += (saved.empty() ? "" : " ") + std::string(entry);
    }
  }
  for (const KeyBinding &each : bindings_) {
    saved += (saved.empty() ? "" : " ") + std::string(each.id);
    char separator = ':';
    const auto put = [&saved, &separator](const auto &codes) {
      for (const KeyCode code : codes) {
        if (code != kNoKey) {
          saved += separator + std::to_string(code);
          separator = ',';
        }
      }
    };
    put(each.keys);
    put(each.pad);
  }
  cv_keys.set(saved, Layer::Value);
  psx::config::save_settings();
  ++generation_;
  lucent::info("input", "{} is now on code {}", binding->id, key);
}

void KeyMap::reset() {
  listening_.clear();
  cv_keys.set(std::string(), Layer::Value);
  psx::config::save_settings();
  rebuild();
  lucent::info("input", "the keys and controller buttons are the game's own again");
}

std::string KeyMap::describe(const KeyBinding &binding) {
  std::string text;
#ifdef PSXPORT_SDL
  for (const KeyCode key : binding.keys) {
    if (key == kNoKey) {
      continue;
    }
    std::string name;
    if (key < kKeyboardCodes) {
      // The letter printed on the player's keyboard, not the US one at that place.
      const SDL_Keycode printed = SDL_GetKeyFromScancode(static_cast<SDL_Scancode>(key), SDL_KMOD_NONE, false);
      name = SDL_GetKeyName(printed);
      if (name.empty()) {
        name = SDL_GetScancodeName(static_cast<SDL_Scancode>(key));
      }
    } else {
      constexpr std::array<const char *, kKeyCodes - kFirstMouseButton> kNames{
          "Left Mouse", "Middle Mouse", "Right Mouse", "Mouse 4", "Mouse 5", "Wheel Up", "Wheel Down"};
      name = kNames[key - kFirstMouseButton];
    }
    text += (text.empty() ? "" : ", ") + name;
  }
#else
  (void)binding;
#endif
  return text;
}

} // namespace psx::input
