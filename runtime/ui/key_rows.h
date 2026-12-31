// psx::ui::KeyRows — the rows of the menu's Controls page: which key or mouse button, and which controller button, does
// each of the title's actions, whose button pictures the prompts show, and the touch controls' size and places.
//
// A document leaves the place: an empty `<div id="key_bindings">`, filled with one `<select-button
// adjust="key:<action>">` and `adjust="pad:<action>"` for each action, `prompts:button_art`, the touch rows, and the
// rows that put the game's own back. A pressed row listens (psx::input::KeyMap::listen) and RmlOverlay hands it the
// next press.
#pragma once

#include "menu_row.h"

#include <memory>
#include <string>
#include <string_view>

class Game;

namespace psx::ui {

class KeyRows {
public:
  static constexpr const char *kHostId = "key_bindings";

  static std::string markup(Game &game);
  // Whether a row's id is one of these rows.
  static bool owns(std::string_view id);
  // Null for an id that names none of them.
  static std::unique_ptr<RowBinding> bind(std::string_view id, Game *game);
};

} // namespace psx::ui
