// What an option is in each preset (psx::game::Presets, plan 0311), said where the option is declared.
//
// The rule that sorts one: if it draws something the game's artists did not make, it is Reimagined's; if it shows their
// work better or makes the game easier to handle, it is Modern's.
#pragma once

#include <cstdint>
#include <optional>

namespace psx::game {

enum class Preset : std::uint8_t { Vanilla, Modern, Reimagined };

// The option's value in each preset; a preset without one leaves the option as it is, and the option does not count
// for whether that preset is in use.
struct PresetValues {
  bool declared = false;
  std::optional<long> vanilla{};
  std::optional<long> modern{};
  std::optional<long> reimagined{};

  constexpr std::optional<long> in(Preset preset) const {
    switch (preset) {
    case Preset::Vanilla:
      return vanilla;
    case Preset::Modern:
      return modern;
    case Preset::Reimagined:
      return reimagined;
    }
    return std::nullopt;
  }
};

// Modern's, and Reimagined's with it.
constexpr PresetValues presetModern(long vanilla, long modern) {
  return {.declared = true, .vanilla = vanilla, .modern = modern, .reimagined = modern};
}
// Reimagined's alone.
constexpr PresetValues presetReimagined(long off, long on) {
  return {.declared = true, .vanilla = off, .modern = off, .reimagined = on};
}
// Chosen one by one (a mod that changes how the game plays, an added pack): Vanilla turns it off, the others leave it.
constexpr PresetValues presetChosen(long off) {
  return {.declared = true, .vanilla = off};
}
// The player's own in every preset: keys, volumes, language, the game's own options.
constexpr PresetValues presetLeftAlone() {
  return {.declared = true};
}

} // namespace psx::game
