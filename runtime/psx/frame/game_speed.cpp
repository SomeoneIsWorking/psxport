#include "game_speed.h"

#include "config_var.h"
#include "game.h"

#include <lucent/log.h>

#include <array>

namespace psx::frame {
namespace {

psx::config::Var<long> cvSpeed("PSXPORT_SPEED_UP", 3, psx::config::kSaved);
psx::config::Var<long> cvSwitch("PSXPORT_SPEED_UP_SWITCH", 0, psx::config::kSaved);
const psx::config::Registration kRegistration{cvSpeed, cvSwitch};

constexpr std::array<const char *, 3> kSpeeds{"2 times", "3 times", "4 times"};
constexpr std::array<const char *, 2> kKinds{"While held", "On and off"};

const std::array<psx::game::TitleIntSetting, 2> kSettings{{
    {.id = "speed_up",
     .label = "Speed Up",
     .unit = "",
     .var = &cvSpeed,
     .range = {.min = 2, .max = 4, .step = 1},
     .labels = kSpeeds,
     .preset = psx::game::presetLeftAlone()},
    {.id = "speed_up_switch",
     .label = "Speed Up Key",
     .unit = "",
     .var = &cvSwitch,
     .range = {.min = 0, .max = 1, .step = 1},
     .labels = kKinds,
     .preset = psx::game::presetLeftAlone()},
}};

} // namespace

void GameSpeed::update(const Game &game) {
  const bool down = game.pad.actionDown(kSpeedUpAction);
  const bool switches = cvSwitch.get() != 0;
  switchedOn_ = switches && switchedOn_ != (down && !wasDown_);
  wasDown_ = down;
  const bool on = (switches ? switchedOn_ : down) && !game.rml_overlay.visible();
  const int factor = on ? static_cast<int>(kSettings.front().range.clamp(cvSpeed.get())) : 1;
  if (factor != factor_) {
    factor_ = factor;
    lucent::info("speed", "the game runs at {} times its speed", factor);
  }
}

std::span<const psx::game::TitleIntSetting> GameSpeed::settings() {
  return kSettings;
}

} // namespace psx::frame
