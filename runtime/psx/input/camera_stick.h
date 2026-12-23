// camera_stick.h — the right stick as a title camera's look: which way it turns and tilts, and its shared settings
// rows.
#pragma once

#include "title_settings.h"

#include <span>

namespace psx::input {

// What the right stick does to a title's camera (GameRuntime::cameraStickAxes).
enum class CameraStickAxes { None, Turn, TurnAndTilt };

// Where the stick points the view: +x right, +y up, in the unit of the reading it came from.
struct CameraLook {
  double x = 0.0;
  double y = 0.0;
};

// A stick reading (+x pushed right, +y pushed up) as a look: stick right looks right and stick up looks up, unless the
// player inverted that axis. A title whose guest reads the stick itself passes the guest's reading through this; the
// others take Pad::cameraStick(). Either way the title adds no sign of its own.
CameraLook cameraLookFrom(CameraLook pushed);

// Invert Camera Left/Right and Up/Down, for the axes the title's camera has.
std::span<const psx::game::TitleIntSetting> cameraStickSettings(CameraStickAxes axes);

} // namespace psx::input
