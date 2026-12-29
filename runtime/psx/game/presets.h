// Presets — Vanilla, Modern and Reimagined: every option a preset covers, set at once (plan 0311).
//
// A title takes part through GameRuntime::offersPresets(). What an option is in each preset is said where the option is
// declared (PresetValues), and the preset in use is worked out from the options' values, never stored.
#pragma once

#include "preset_values.h"

#include <optional>
#include <string>
#include <vector>

class Game;

namespace psx::game {

class Presets {
public:
  explicit Presets(Game &game) : game_(game) {}

  // Refuses a title that takes part with an option that does not say what it is in a preset.
  void requireDeclared() const;

  // Whether the title has the preset: Reimagined only where it turns something on.
  bool has(Preset preset) const;
  // The preset in use; none is Custom.
  std::optional<Preset> current() const;

  struct Change {
    std::string option; // the option's menu row id; empty for one no row shows
    std::string name;   // what it is called where the menu has no row for it
    std::string from;
    std::string to;
  };
  // What choosing `preset` would change.
  std::vector<Change> changes(Preset preset) const;
  void choose(Preset preset);

  // Draws 3D as the console did while Vanilla is in use: once a sealed frame.
  void sync();

private:
  bool matches(Preset preset) const;

  Game &game_;
};

} // namespace psx::game
