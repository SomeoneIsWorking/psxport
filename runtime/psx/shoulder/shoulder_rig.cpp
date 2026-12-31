#include "shoulder/shoulder_rig.h"

#include <algorithm>
#include <cmath>

namespace psx::shoulder {
namespace {

using lucent::rotation::Matrix3;
using lucent::rotation::Vector3;

// In eye heights.
constexpr double kWallMargin = 0.1;
constexpr double kSideMargin = 0.2; // a wall nearer beside the eye fills that side of the picture

constexpr double kHeadEase = 0.45;
constexpr double kReturnEase = 0.18; // from a wall; towards it the camera moves at once

double toward(double now, double wanted) {
  return wanted < now ? wanted : now + (wanted - now) * kReturnEase;
}

} // namespace

void ShoulderRig::forget() {
  *this = {};
}

void ShoulderRig::follow(const Vector3 &head, double eyeHeight) {
  eyeHeight_ = eyeHeight;
  const bool near = placed_ && std::abs(head[1] - pivot_[1]) < 2.0 * eyeHeight_;
  pivot_ = {head[0], near ? std::lerp(pivot_[1], head[1], kHeadEase) : head[1], head[2]};
}

Vector3 ShoulderRig::stand(const Matrix3 &axes, const Framing &framing, const Clearance &clearance) {
  const Vector3 right = columnOf(axes, 0);
  const Vector3 down = columnOf(axes, 1);
  const Vector3 back = pointAlong({}, columnOf(axes, 2), -1.0);
  const double margin = kWallMargin * eyeHeight_;
  const Vector3 head = pointAlong(pivot_, {0.0, -1.0, 0.0}, framing.rise * eyeHeight_);
  const double beside = kSideMargin * eyeHeight_;
  const double side = clearance(head, right, framing.side * eyeHeight_, beside);
  side_ = placed_ ? toward(side_, side) : side;
  const Vector3 shoulder = pointAlong(head, right, side_);
  // The eye and the corners of what is right before it.
  double free = framing.back * eyeHeight_;
  for (const double across : {-1.0, 1.0}) {
    for (const double over : {-1.0, 1.0}) {
      const Vector3 corner = pointAlong(pointAlong(shoulder, right, across * beside * 0.8), down, over * margin * 0.6);
      free = std::min(free, clearance(corner, back, free, margin));
    }
  }
  // And the head stays in sight past a post.
  const Vector3 behind = pointAlong(shoulder, back, free);
  if (const double sight = distanceBetween(pivot_, behind); sight > 0.0) {
    const Vector3 line =
        pointAlong({}, {behind[0] - pivot_[0], behind[1] - pivot_[1], behind[2] - pivot_[2]}, 1.0 / sight);
    free *= clearance(pivot_, line, sight, margin) / sight;
  }
  distance_ = placed_ ? toward(distance_, free) : free;
  placed_ = true;
  return pointAlong(shoulder, back, distance_);
}

} // namespace psx::shoulder
