#include "shoulder/view_angles.h"

#include <cmath>
#include <cstddef>

namespace psx::shoulder {

using lucent::rotation::Matrix3;
using lucent::rotation::Vector3;

Matrix3 viewAxes(const ViewAngles &view) {
  const double sy = std::sin(view.yaw * kRadiansPerUnit);
  const double cy = std::cos(view.yaw * kRadiansPerUnit);
  const double sx = std::sin(view.pitch * kRadiansPerUnit);
  const double cx = std::cos(view.pitch * kRadiansPerUnit);
  return {{{cy, sy * sx, sy * cx}, {0.0, cx, -sx}, {-sy, cy * sx, cy * cx}}};
}

double turnBetween(double from, double to) {
  return std::remainder(to - from, kUnitsPerTurn);
}

ViewAngles viewAlong(const Vector3 &direction) {
  return {.yaw = std::atan2(direction[0], direction[2]) / kRadiansPerUnit,
          .pitch = std::atan2(-direction[1], std::hypot(direction[0], direction[2])) / kRadiansPerUnit};
}

Vector3 pointAlong(const Vector3 &from, const Vector3 &direction, double length) {
  Vector3 out = from;
  for (std::size_t axis = 0; axis < out.size(); ++axis) {
    out[axis] += direction[axis] * length;
  }
  return out;
}

Vector3 columnOf(const Matrix3 &axes, std::size_t index) {
  return {axes[0][index], axes[1][index], axes[2][index]};
}

double distanceBetween(const Vector3 &a, const Vector3 &b) {
  return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}

} // namespace psx::shoulder
