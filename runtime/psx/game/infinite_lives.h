// infinite_lives.h — Infinite Lives, one setting for every title that counts lives: a death takes none, so the game
// over is never reached. A title lists infiniteLivesSetting() among its own rows and holds a SpareLife around its
// routine that takes the life.
#pragma once

#include "title_settings.h"

#include <cstdint>

class Core;

namespace psx::game {

[[nodiscard]] bool infiniteLivesOn();
[[nodiscard]] TitleIntSetting infiniteLivesSetting();

// Where a title counts its lives.
struct LifeCount {
  std::uint32_t address = 0;
  bool byte = false; // a signed byte, else a word
};

// While it lives, the count holds one life more, so a death always finds one to take; then the count is as before.
// Nothing with the setting off.
class SpareLife {
public:
  SpareLife(Core &core, LifeCount count);
  ~SpareLife();
  SpareLife(const SpareLife &) = delete;
  SpareLife &operator=(const SpareLife &) = delete;
  SpareLife(SpareLife &&) = delete;
  SpareLife &operator=(SpareLife &&) = delete;

private:
  void write(std::int32_t lives);

  Core &core_;
  LifeCount count_;
  std::int32_t kept_ = 0;
  bool on_ = false;
};

} // namespace psx::game
