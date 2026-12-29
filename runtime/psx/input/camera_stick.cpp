#include "camera_stick.h"

#include "enhancement_gate.h"

#include <array>

namespace psx::input {
namespace {

psx::config::Var<long> cvInvertX("PSXPORT_CAMERA_INVERT_X", 0, psx::config::kSaved);
psx::config::Var<long> cvInvertY("PSXPORT_CAMERA_INVERT_Y", 0, psx::config::kSaved);
const psx::config::Registration kRegistration{cvInvertX, cvInvertY};

constexpr std::array<const char *, 2> kOffOn{"Off", "On"};

const std::array<psx::game::TitleIntSetting, 2> kSettings{{
    {.id = "camera_invert_x",
     .label = "Invert Camera Left/Right",
     .unit = "",
     .var = &cvInvertX,
     .range = {.min = 0, .max = 1, .step = 1},
     .labels = kOffOn,
     .preset = psx::game::presetLeftAlone()},
    {.id = "camera_invert_y",
     .label = "Invert Camera Up/Down",
     .unit = "",
     .var = &cvInvertY,
     .range = {.min = 0, .max = 1, .step = 1},
     .labels = kOffOn,
     .preset = psx::game::presetLeftAlone()},
}};

} // namespace

CameraLook cameraLookFrom(CameraLook pushed) {
  return {.x = cvInvertX.get() != 0 ? -pushed.x : pushed.x, .y = cvInvertY.get() != 0 ? -pushed.y : pushed.y};
}

std::span<const psx::game::TitleIntSetting> cameraStickSettings(CameraStickAxes axes) {
  switch (axes) {
  case CameraStickAxes::None:
    return {};
  case CameraStickAxes::Turn:
    return std::span(kSettings).first(1);
  case CameraStickAxes::TurnAndTilt:
    return kSettings;
  }
  return {};
}

} // namespace psx::input
