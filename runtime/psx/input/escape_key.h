// escape_key.h - psx::input::EscapeKey: the one way out. Esc, the controller's menu button and the touch screen's come
// here when none of the port's menus is open: a movie or scene is skipped, the game is paused with its own pause menu,
// a menu of the game goes back one step, and only where the game has none of these the port's menu opens (plan 0310).
//
// The game's share is a press of its own button in the pad mask, so a recording and its replay agree.
#pragma once

#include <cstdint>

class Game;

namespace psx::input {

class HostInput;

// What Esc does on the screen the game shows now.
struct EscapeStep {
  enum class Kind : std::uint8_t { PortMenu, Pause, Back };
  Kind kind = Kind::PortMenu;
  std::uint16_t button = 0; // the game's own, which pauses it or goes back (kButton*)

  static constexpr EscapeStep pause(std::uint16_t button) {
    return {.kind = Kind::Pause, .button = button};
  }
  static constexpr EscapeStep back(std::uint16_t button) {
    return {.kind = Kind::Back, .button = button};
  }
};

class EscapeKey {
public:
  // Pressed with none of the port's menus open.
  void press() {
    asked_ = true;
  }
  // Once per input turn: `mask`, active low, with the game's buttons this stands for.
  std::uint16_t apply(Game &game, const HostInput &host, std::uint16_t mask);

private:
  // Input turns a press lasts, and how long the game may take to show its pause before the port's menu opens instead.
  static constexpr int kPressTurns = 4;
  static constexpr int kPauseTurns = 40;
  // Display fields the skip prompt stays, about four seconds.
  static constexpr std::uint64_t kPromptFields = 240;

  std::uint16_t skip(Game &game, const HostInput &host, std::uint16_t down);

  bool asked_ = false;
  std::uint16_t button_ = 0;
  int pressTurns_ = 0;
  int pauseTurns_ = 0;
  std::uint64_t promptEnds_ = 0; // the display field
  bool skipping_ = false;        // a skippable screen is up
  bool released_ = false;        // no skip key is left from the screen before it
};

} // namespace psx::input
