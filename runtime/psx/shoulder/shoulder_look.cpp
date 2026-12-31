#include "shoulder/shoulder_look.h"

#include "core.h"
#include "game.h"

#include <algorithm>
#include <cmath>

namespace psx::shoulder {
namespace {

// A full push, in angle units a tick: about 240 and 140 degrees a second.
constexpr double kStickYaw = 92.0;
constexpr double kStickPitch = 54.0;
// The most the stick's rate grows in a tick; it falls at once.
constexpr double kStickStep = 26.0;
constexpr double kStickAiming = 0.45;
constexpr double kStickOnTarget = 0.6;
// As the titles' follow cameras: an angle unit a count, after the player's sensitivity.
constexpr double kMouseUnitsPerCount = 1.0;
constexpr double kMouseAiming = 0.6;

double eased(double rate, double wanted, double ticks) {
  const double step = kStickStep * ticks;
  return std::clamp(wanted, std::min(rate, 0.0) - step, std::max(rate, 0.0) + step);
}

} // namespace

ViewAngles ShoulderLook::turn(Core &core, const LookPace &pace) {
  // Every source adds its own turn here, already in the player's directions: +yaw right, +pitch up.
  const psx::input::CameraLook push = core.game->pad.cameraStick();
  const double reach = std::hypot(push.x, push.y); // squared below: small pushes are fine aiming
  const double slower = std::lerp(1.0, kStickAiming, pace.aiming) * (pace.onTarget ? kStickOnTarget : 1.0);
  stick_.yaw = eased(stick_.yaw, push.x * reach * kStickYaw * slower, pace.ticks);
  stick_.pitch = eased(stick_.pitch, push.y * reach * kStickPitch * slower, pace.ticks);
  const psx::input::MouseMotion mouse = core.game->pad.mouseLook();
  const double counts = kMouseUnitsPerCount * std::lerp(1.0, kMouseAiming, pace.aiming);
  return {.yaw = stick_.yaw * pace.ticks + mouse.x * counts, .pitch = stick_.pitch * pace.ticks - mouse.y * counts};
}

void ShoulderLook::rest() {
  stick_ = {};
}

} // namespace psx::shoulder
