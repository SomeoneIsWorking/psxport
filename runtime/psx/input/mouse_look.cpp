#include "mouse_look.h"

#include "enhancement_gate.h"

#include <array>
#include <cmath>

namespace psx::input {
namespace {

psx::config::Var<long> cvMouseLook("PSXPORT_MOUSE_LOOK", 1, psx::config::kSaved);
psx::config::Var<long> cvSensitivity("PSXPORT_MOUSE_SENSITIVITY", 100, psx::config::kSaved);
psx::config::Var<long> cvInvertX("PSXPORT_MOUSE_INVERT_X", 0, psx::config::kSaved);
psx::config::Var<long> cvInvertY("PSXPORT_MOUSE_INVERT_Y", 0, psx::config::kSaved);
const psx::config::Registration kRegistration{cvMouseLook, cvSensitivity, cvInvertX, cvInvertY};

constexpr std::array<const char *, 2> kOffOn{"Off", "On"};

const std::array<psx::game::TitleIntSetting, 4> kSettings{{
    {.id = "mouse_look",
     .label = "Mouse Look",
     .unit = "",
     .var = &cvMouseLook,
     .range = {.min = 0, .max = 1, .step = 1},
     .labels = kOffOn,
     .preset = psx::game::presetModern(0, 1)},
    {.id = "mouse_sensitivity",
     .label = "Mouse Sensitivity",
     .unit = "%",
     .var = &cvSensitivity,
     .range = {.min = 25, .max = 400, .step = 25},
     .preset = psx::game::presetLeftAlone()},
    {.id = "mouse_invert_x",
     .label = "Invert Mouse Left/Right",
     .unit = "",
     .var = &cvInvertX,
     .range = {.min = 0, .max = 1, .step = 1},
     .labels = kOffOn,
     .preset = psx::game::presetLeftAlone()},
    {.id = "mouse_invert_y",
     .label = "Invert Mouse Up/Down",
     .unit = "",
     .var = &cvInvertY,
     .range = {.min = 0, .max = 1, .step = 1},
     .labels = kOffOn,
     .preset = psx::game::presetLeftAlone()},
}};
const psx::game::TitleIntSetting &kSensitivity = kSettings[1];

} // namespace

MouseSteps MouseTurn::take(MouseMotion motion, double stepsPerCount) {
  const double x = rest_.x + motion.x * stepsPerCount;
  const double y = rest_.y + motion.y * stepsPerCount;
  const MouseSteps steps{.x = static_cast<std::int32_t>(std::trunc(x)), .y = static_cast<std::int32_t>(std::trunc(y))};
  rest_ = {.x = x - steps.x, .y = y - steps.y};
  return steps;
}

bool mouseLookOn() {
  return psx::config::enh_int(cvMouseLook) != 0;
}

MouseMotion mouseLookFrom(MouseMotion counts) {
  const double scale = static_cast<double>(kSensitivity.range.clamp(cvSensitivity.get())) / 100.0;
  return {.x = counts.x * (cvInvertX.get() != 0 ? -scale : scale),
          .y = counts.y * (cvInvertY.get() != 0 ? -scale : scale)};
}

std::span<const psx::game::TitleIntSetting> mouseLookSettings() {
  return kSettings;
}

} // namespace psx::input
