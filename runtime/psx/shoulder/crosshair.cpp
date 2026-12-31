#include "shoulder/crosshair.h"

#include "core.h"
#include "host_packets.h"
#include "projected_vertex.h"

#include <array>

namespace psx::shoulder {
namespace {

// In lines of the guest's picture.
constexpr float kGap = 2.6F;
constexpr float kArm = 3.6F;
constexpr float kHalfWidth = 0.42F;
constexpr float kRim = 0.38F;

struct Box {
  float left;
  float top;
  float right;
  float bottom;
};

constexpr std::uint32_t kFlatQuad = 0x28000000u;

} // namespace

void drawCrosshair(Core &core, std::uint32_t root, std::uint32_t node, const Crosshair &crosshair) {
  const float gap = kGap * crosshair.spread;
  const float end = gap + kArm;
  const std::array<Box, 5> parts{{{-end, -kHalfWidth, -gap, kHalfWidth},
                                  {gap, -kHalfWidth, end, kHalfWidth},
                                  {-kHalfWidth, -end, kHalfWidth, -gap},
                                  {-kHalfWidth, gap, kHalfWidth, end},
                                  {-kHalfWidth, -kHalfWidth, kHalfWidth, kHalfWidth}}};
  const auto draw = [&](const Box &box, float rim, std::uint32_t colour) {
    const auto corner = [&](float x, float y) {
      return gte::ProjectedVertex::nearest(
          {.x = crosshair.x + x * crosshair.columnsPerLine, .y = crosshair.y + y, .placed = 1u});
    };
    gpu::PacketBuffer<5> packet;
    packet.store(0, kFlatQuad | colour);
    packet.storeVertex(1, corner(box.left - rim, box.top - rim));
    packet.storeVertex(2, corner(box.right + rim, box.top - rim));
    packet.storeVertex(3, corner(box.left - rim, box.bottom + rim));
    packet.storeVertex(4, corner(box.right + rim, box.bottom + rim));
    core.hostPackets.insertAfter(core, root, node, packet.view(), 0u);
  };
  for (const Box &box : parts) {
    draw(box, kRim, 0u);
  }
  for (const Box &box : parts) {
    draw(box, 0.0F, crosshair.colour);
  }
}

} // namespace psx::shoulder
