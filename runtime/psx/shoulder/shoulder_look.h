// shoulder_look.h — how far the player turns an over-the-shoulder view in a logic tick: the right stick and the mouse,
// added together.
#pragma once

#include "shoulder/view_angles.h"

class Core;

namespace psx::shoulder {

struct LookPace {
  double ticks = 1.0;    // the time this turn covers, in thirtieths of a second
  double aiming = 0.0;   // 0 to 1, how far a closer aim is in; it turns slower
  bool onTarget = false; // a target stands under the crosshair: the stick, coarser than a mouse, turns slower
};

class ShoulderLook {
public:
  ViewAngles turn(Core &core, const LookPace &pace);
  void rest();

private:
  ViewAngles stick_; // the stick's rate, in angle units a tick
};

} // namespace psx::shoulder
