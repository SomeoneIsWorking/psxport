// view_angles.h — a view by its yaw and pitch, 4096 units a turn; y points down, a rising yaw looks right and a
// positive pitch looks up.
#pragma once

#include <lucent/rotation.h>

#include <cstddef>
#include <numbers>

namespace psx::shoulder {

inline constexpr double kUnitsPerTurn = 4096.0;
inline constexpr double kRadiansPerUnit = std::numbers::pi / 2048.0;

struct ViewAngles {
  double yaw = 0.0;
  double pitch = 0.0;
};

// Its world rotation, RotY * RotX: the columns are the view's right, down and forward.
lucent::rotation::Matrix3 viewAxes(const ViewAngles &view);
// The turn from one angle to another, within half a turn either way.
double turnBetween(double from, double to);
// The view along `direction`, which is no zero vector.
ViewAngles viewAlong(const lucent::rotation::Vector3 &direction);

// `from` moved `length` along `direction`.
lucent::rotation::Vector3
pointAlong(const lucent::rotation::Vector3 &from, const lucent::rotation::Vector3 &direction, double length);
lucent::rotation::Vector3 columnOf(const lucent::rotation::Matrix3 &axes, std::size_t index);
double distanceBetween(const lucent::rotation::Vector3 &a, const lucent::rotation::Vector3 &b);

} // namespace psx::shoulder
