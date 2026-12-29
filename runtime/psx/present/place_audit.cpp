#include "place_audit.h"

#include "core.h"
#include "frame_record.h"
#include "owner_ledger.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <span>
#include <utility>
#include <variant>
#include <vector>

namespace psx::present {
namespace {

struct Tally {
  std::uint64_t polygons = 0;
  std::uint64_t noPlace = 0;
  std::uint64_t noDepth = 0; // textured, with a place
  std::uint64_t area = 0;    // native pixels of the bounding boxes of both
  std::uint32_t packet = 0;  // one of them
};

bool upright(std::span<const RecordVertex> corners) {
  return corners.size() == 4 && corners[0].x == corners[2].x && corners[1].x == corners[3].x &&
         corners[0].y == corners[1].y && corners[2].y == corners[3].y;
}

bool hasNoPlace(const RecordVertex &corner) {
  return corner.focal == 0.0f && corner.depth == 0.0f && corner.subX == 0.0f && corner.subY == 0.0f && !corner.placed;
}

bool hasNoDepth(const RecordVertex &corner) {
  return corner.depth == 0.0f;
}

std::uint64_t boxArea(std::span<const RecordVertex> corners) {
  const auto [left, right] = std::ranges::minmax_element(corners, {}, &RecordVertex::x);
  const auto [top, bottom] = std::ranges::minmax_element(corners, {}, &RecordVertex::y);
  return static_cast<std::uint64_t>(right->x - left->x) * static_cast<std::uint64_t>(bottom->y - top->y);
}

std::uint32_t writerOf(const Core &core, const DrawPrimitive &primitive) {
  const GuestWriter *writer = core.owners.writer(primitive.owner);
  if (writer == nullptr) {
    return primitive.site;
  }
  return writer->function != 0 ? writer->function : writer->blockPc;
}

} // namespace

std::string describePlaces(Core &core, const FrameRecord &record) {
  std::map<std::uint32_t, Tally> writers;
  for (const RecordEntry &entry : record.entries()) {
    const DrawPrimitive *primitive = std::get_if<DrawPrimitive>(&entry);
    if (primitive == nullptr || primitive->kind != PrimitiveKind::Polygon) {
      continue;
    }
    const std::span corners(primitive->vertices.data(), static_cast<std::size_t>(primitive->vertexCount));
    const bool noPlace = std::ranges::any_of(corners, hasNoPlace);
    if (noPlace && upright(corners)) {
      continue;
    }
    Tally &tally = writers[writerOf(core, *primitive)];
    ++tally.polygons;
    if (!noPlace && !(primitive->textured && std::ranges::any_of(corners, hasNoDepth))) {
      continue;
    }
    ++(noPlace ? tally.noPlace : tally.noDepth);
    tally.area += boxArea(corners);
    tally.packet = primitive->packet;
  }
  std::vector<std::pair<std::uint32_t, Tally>> rows(writers.begin(), writers.end());
  std::erase_if(rows, [](const auto &row) {
    return row.second.noPlace + row.second.noDepth == 0u;
  });
  std::ranges::sort(rows, std::ranges::greater{}, [](const auto &row) {
    return row.second.area;
  });
  std::string text = lucent::format("{} of {} writer(s) with polygons that can wobble", rows.size(), writers.size());
  for (const auto &[writer, tally] : rows) {
    text += lucent::format(
        "\n0x{:08X}: {} polygons, {} without a place, {} textured without a depth, {} px, packet 0x{:08X}",
        writer,
        tally.polygons,
        tally.noPlace,
        tally.noDepth,
        tally.area,
        tally.packet);
  }
  return text;
}

} // namespace psx::present
