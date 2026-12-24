// menu_pause.h - class psx::frame::MenuPause: the game stands still behind a menu the player opened with Esc, the
// controller's menu button or the touch screen's (plan 0281).
//
// A menu the game opened itself, from its title or pause screen, keeps the game running: the game holds itself there
// and its screens follow the menu.
#pragma once

#include <cstdint>

class Game;

namespace psx::frame {

class MenuPause {
public:
  // Before each step: whether the game takes none now. After the menu opens, and after each setting changed in it, a
  // few steps pass so the picture behind the menu shows it.
  bool holds(const Game &game);

private:
  static constexpr int kStepsToShow = 6;

  bool open_ = false;
  int steps_ = 0;
  std::uint32_t settings_ = 0;
};

} // namespace psx::frame
