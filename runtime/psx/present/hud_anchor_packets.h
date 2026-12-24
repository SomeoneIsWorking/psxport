// hud_anchor_packets.h — a guest HUD element drawn at an authored 4:3 place, moved to the drawn picture's edge under a
// widening.
#pragma once

#include "core.h"
#include "gp0_primitive_decode.h"
#include "guest_widescreen_projection.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace psx::present {

// The packets one element drawer took from a bump pool, [first, end): libgpu packets laid end to end.
struct HudElementPackets {
  std::uint32_t first = 0;
  std::uint32_t end = 0;
};

namespace hud_anchor_detail {
inline constexpr std::uint32_t kRam = 0x00FFFFFFu;
inline std::uint32_t packetEnd(Core &core, std::uint32_t packet) {
  return packet + (core.mem_r8(packet + 3u) + 1u) * 4u;
}
} // namespace hud_anchor_detail

// Every packet of `element` moved `dx` columns through the host packets of the walk from `walkRoot`.
inline void moveHudElement(Core &core, std::uint32_t walkRoot, HudElementPackets element, int dx) {
  using hud_anchor_detail::kRam;
  if (dx == 0) {
    return;
  }
  for (std::uint32_t packet = element.first & kRam; packet < (element.end & kRam);
       packet = hud_anchor_detail::packetEnd(core, packet)) {
    core.hostPackets.moveX(core, walkRoot, packet | 0x80000000u, dx);
  }
}

// The columns an element's packets cover.
struct HudColumns {
  gpu::PacketColumns covered;

  // Widened to the columns the guest packet at `packet` covers.
  void include(Core &core, std::uint32_t packet) {
    std::array<std::uint32_t, 0xFF> words{};
    const std::size_t count = core.mem_r8(packet + 3u);
    for (std::size_t word = 0; word < count; ++word) {
      words[word] = core.mem_r32(packet + 4u + static_cast<std::uint32_t>(word) * 4u);
    }
    if (const gpu::PacketColumns columns = gpu::packetColumns(std::span(words.data(), count)); !columns.empty()) {
      covered.include(columns.left, columns.right);
    }
  }

  // The columns an element moves under a widening: to the drawn picture's left edge when it is wholly left of
  // `centreColumn`, to the right edge when it is wholly right of it, none when it is across it.
  [[nodiscard]] int towardEdge(const HorizontalMargins &edges, int centreColumn) const {
    if (covered.empty()) {
      return 0;
    }
    if (covered.right <= centreColumn) {
      return -edges.left;
    }
    return covered.left >= centreColumn ? edges.right : 0;
  }
};

// Consecutive ordering-table slots as they stand now, to tell the packets a drawer links into them from here on.
class HudSlots {
public:
  static constexpr std::size_t kMostSlots = 16;

  HudSlots(Core &core, std::uint32_t firstSlot, std::size_t count) : first_(firstSlot), count_(count) {
    assert(count <= kMostSlots);
    for (std::size_t slot = 0; slot < count_; ++slot) {
      heads_[slot] = head(core, slot);
    }
  }

  [[nodiscard]] std::vector<std::uint32_t> linkedSince(Core &core) const {
    std::vector<std::uint32_t> packets;
    for (std::size_t slot = 0; slot < count_; ++slot) {
      for (std::uint32_t packet = head(core, slot); packet != heads_[slot] && packets.size() < kMostPackets;
           packet = core.mem_r32(packet | 0x80000000u) & hud_anchor_detail::kRam) {
        packets.push_back(packet | 0x80000000u);
      }
    }
    return packets;
  }

private:
  // More than any HUD links: a walk past it met a slot that was cleared.
  static constexpr std::size_t kMostPackets = 2048;

  [[nodiscard]] std::uint32_t head(Core &core, std::size_t slot) const {
    return core.mem_r32(first_ + static_cast<std::uint32_t>(slot) * 4u) & hud_anchor_detail::kRam;
  }

  std::uint32_t first_;
  std::size_t count_;
  std::array<std::uint32_t, kMostSlots> heads_{};
};

// An element wholly on one side of `centreColumn` moves to the drawn picture's edge on that side, through the host
// packets of the walk from `walkRoot`; one across it stays. The columns it moved, which a partner drawn elsewhere takes
// too. `row` says whether it stands in the corner touch leaves free. Guest RAM is unchanged, and with no margins drawn
// nothing moves.
inline int anchorHudElement(
    Core &core, std::uint32_t walkRoot, HudElementPackets element, int centreColumn, HudRow row = HudRow::Other) {
  using hud_anchor_detail::kRam;
  const HorizontalMargins edges = hudMargins(core, row);
  if (edges.total() == 0) {
    return 0;
  }
  HudColumns columns;
  for (std::uint32_t packet = element.first & kRam; packet < (element.end & kRam);
       packet = hud_anchor_detail::packetEnd(core, packet)) {
    columns.include(core, packet);
  }
  const int dx = columns.towardEdge(edges, centreColumn);
  moveHudElement(core, walkRoot, element, dx);
  return dx;
}

} // namespace psx::present
