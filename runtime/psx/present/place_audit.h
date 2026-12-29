// place_audit.h — which guest code drew polygons that can wobble (the `places` verb).
//
// A polygon whose corners carry no place (GtePlace) lands on whole native pixels, so it shakes as the camera moves; a
// textured one without a depth keeps the console's flat texture walk, so its texture bends.
#pragma once

#include <string>

class Core;

namespace psx::present {

class FrameRecord;

// A line per writer of `record`'s polygons that has any of them, the largest area first. Upright rectangles without a
// place are the title's 2D and are left out. Writers have names while the `owners` channel is on.
std::string describePlaces(Core &core, const FrameRecord &record);

} // namespace psx::present
