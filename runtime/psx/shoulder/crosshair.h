// crosshair.h — the port's own crosshair, for a title whose game has none that stays in the middle of the picture.
#pragma once

#include <cstdint>

class Core;

namespace psx::shoulder {

struct Crosshair {
  float x = 0.0F; // its middle, in the guest's screen coordinates
  float y = 0.0F;
  float columnsPerLine = 1.0F;      // how many columns are as wide as a line is high
  float spread = 1.0F;              // how far the arms stand from the middle
  std::uint32_t colour = 0xFFFFFFu; // 0xBBGGRR
};

// Drawn right after the packet of `node` in the walk from `root` (HostPackets).
void drawCrosshair(Core &core, std::uint32_t root, std::uint32_t node, const Crosshair &crosshair);

} // namespace psx::shoulder
