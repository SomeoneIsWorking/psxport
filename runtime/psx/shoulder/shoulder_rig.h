// shoulder_rig.h — where an over-the-shoulder camera stands: behind a character's right shoulder, pulled in by what
// the title's own world says is in the way. The title gives the head's place, the framing and a ray of its own.
#pragma once

#include "shoulder/view_angles.h"

#include <lucent/rotation.h>

#include <functional>

namespace psx::shoulder {

// The camera from the head, in heights of the character's eyes.
struct Framing {
  double side = 0.0;
  double rise = 0.0;
  double back = 0.0;
};

class ShoulderRig {
public:
  // How far a camera gets from `from` along the unit vector `direction`, up to `length`, staying `margin` off what it
  // meets.
  using Clearance = std::function<double(
      const lucent::rotation::Vector3 &from, const lucent::rotation::Vector3 &direction, double length, double margin)>;

  // The next place starts as if the camera had always been there.
  void forget();
  // The character's head this tick. Steps and crouching move it at once; the camera follows.
  void follow(const lucent::rotation::Vector3 &head, double eyeHeight);
  // The camera's place for a view along `axes`. A wall moves it at once, and it comes back slowly.
  lucent::rotation::Vector3
  stand(const lucent::rotation::Matrix3 &axes, const Framing &framing, const Clearance &clearance);

  // Where the view turns about: the head.
  [[nodiscard]] const lucent::rotation::Vector3 &pivot() const {
    return pivot_;
  }
  [[nodiscard]] double eyeHeight() const {
    return eyeHeight_;
  }

private:
  lucent::rotation::Vector3 pivot_{};
  double eyeHeight_ = 0.0;
  double side_ = 0.0; // the shoulder's distance from the head, and the eye's behind it, as the walls allow
  double distance_ = 0.0;
  bool placed_ = false;
};

} // namespace psx::shoulder
