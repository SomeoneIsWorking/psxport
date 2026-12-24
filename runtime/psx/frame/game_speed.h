// game_speed.h - class psx::frame::GameSpeed: how many times its own speed the game runs at (plan 0288).
//
// The player holds the "speed_up" action, or presses it to switch when the setting says so. The game runs the same
// frames, each shown for a share of its time; meanwhile no in-betweens are drawn and the sound is off. Movies keep
// their speed.
#pragma once

#include "title_settings.h"

#include <span>

class Game;

namespace psx::frame {

inline constexpr const char *kSpeedUpAction = "speed_up";

class GameSpeed {
public:
  // Once a frame, before it is presented.
  void update(const Game &game);
  // 1 at the game's own speed.
  int factor() const {
    return factor_;
  }
  bool faster() const {
    return factor_ > 1;
  }

  // The menu's rows, in every title.
  static std::span<const psx::game::TitleIntSetting> settings();

private:
  int factor_ = 1;
  bool wasDown_ = false;
  bool switchedOn_ = false;
};

} // namespace psx::frame
