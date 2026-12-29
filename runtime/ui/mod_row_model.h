// psx::ui::ModRowModel — what a `toggle=` menu row means: the Mods field (or the window's fullscreen) it steps
// and its labels.
#ifndef PSXPORT_UI_MOD_ROW_MODEL_H
#define PSXPORT_UI_MOD_ROW_MODEL_H

#include "preset_values.h"

#include <string>
#include <string_view>
#include <vector>

class Mods;

namespace psx::ui {

class ModRowModel {
public:
  // Whether `id` names a toggle row, so a typo in menu.rml is reported at load.
  static bool knows(std::string_view id);

  // False removes the row: a capability this title does not have.
  static bool available(const Mods &m, std::string_view id);

  // The row's current label; false for an unknown id.
  static bool value_text(const Mods &m, std::string_view id, std::string &out);

  // How many states the row has; 0 for an unknown id.
  static int states(std::string_view id);

  // Step the row `dir` states, wrapping at both ends, and save the settings.
  static void step(Mods &m, std::string_view id, int dir);

  // A Mods row's field, its label for a value and what it is in each preset; the window's and the touchscreen's rows
  // are the player's own. set() saves nothing.
  static int value(const Mods &m, std::string_view id);
  static void set(Mods &m, std::string_view id, int value);
  static std::string label(std::string_view id, int value);
  static psx::game::PresetValues preset(std::string_view id);

  static int toggle_count();
  // Every toggle row, for a menu to be checked against.
  static std::vector<std::string_view> ids();
};

} // namespace psx::ui

#endif
