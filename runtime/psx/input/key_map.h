// key_map.h — class psx::input::KeyMap: the actions of the title being played and the keys that do them now.
//
// The player's own choice (the `keys` setting) or, where there is none, the layout of the title being played. HostInput
// owns the one instance and reads the keyboard through it, GlyphSet names a prompt from it, and the menu's key rows
// change it: a row listens, and the next key, mouse button or turn of the wheel is the action's only one. An action
// that had it as its only one gets the row's old ones in return.
#pragma once

#include "key_layout.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace psx::input {

class KeyMap {
public:
  KeyMap();

  // The layout of the title being played, over the framework's; `quickSaves` keeps the quick save actions. The
  // player's choice outranks both.
  void useLayout(KeyLayout title, bool quickSaves);

  const std::vector<KeyBinding> &bindings() const {
    return bindings_;
  }
  // The first key, and the first controller button, that presses a PSX button; kNoKey for none.
  KeyCode keyFor(std::uint16_t button) const;
  KeyCode padFor(std::uint16_t button) const;
  const KeyBinding *action(std::string_view id) const;
  // The PSX button a key presses, or 0.
  std::uint16_t buttonOf(KeyCode key) const;
  bool bound(KeyCode key) const;
  // Bumped whenever a binding changes.
  std::uint32_t generation() const {
    return generation_;
  }

  // The next key, or with `pad` the next controller button, becomes the action's. Empty while none waits.
  void listen(std::string_view id, bool pad = false) {
    listening_ = id;
    listeningPad_ = pad;
  }
  bool listeningPad() const {
    return listeningPad_;
  }
  const std::string &listening() const {
    return listening_;
  }
  void stopListening() {
    listening_.clear();
  }
  // The key or controller button a listening action waited for; saved.
  void take(KeyCode key);
  // Back to the title's layout, and forgets the player's choice.
  void reset();

  // "Space, K"; empty for an action with no key. GlyphSet::padName names the controller's.
  static std::string describe(const KeyBinding &binding);

private:
  void rebuild();
  const KeyBinding *holder(KeyCode key) const;

  std::vector<KeyBinding> defaults_;
  std::vector<KeyBinding> bindings_;
  const KeyBinding *title_ = nullptr; // the layout defaults_ was made from
  std::string listening_;
  bool listeningPad_ = false;
  std::uint32_t generation_ = 0;
};

} // namespace psx::input
