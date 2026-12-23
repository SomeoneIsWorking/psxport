// mouse_look.h — the mouse as a title camera's look: how far it moved this pad frame, and its shared settings rows.
#pragma once

#include "title_settings.h"

#include <cstdint>
#include <span>

namespace psx::input {

// A distance the mouse moved, in its own counts; +x right, +y down.
struct MouseMotion {
  double x = 0.0;
  double y = 0.0;
};

// Whole camera angle steps of a motion. The fraction left over joins the next one, so a slow turn is not lost.
struct MouseSteps {
  std::int32_t x = 0;
  std::int32_t y = 0;
};
class MouseTurn {
public:
  MouseSteps take(MouseMotion motion, double stepsPerCount);

private:
  MouseMotion rest_;
};

bool mouseLookOn();
// Sensitivity and inversion applied: what Pad::mouseLook hands a title.
MouseMotion mouseLookFrom(MouseMotion counts);
// Mouse Look, Mouse Sensitivity and Invert Mouse Left/Right and Up/Down, on the settings menu of every title whose
// GameRuntime::mouseLook is true.
std::span<const psx::game::TitleIntSetting> mouseLookSettings();

} // namespace psx::input
