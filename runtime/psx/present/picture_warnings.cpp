#include "picture_warnings.h"

#include "core.h"
#include "frame_record.h"
#include "game_runtime.h"
#include "owner_ledger.h"
#include "title_debug_menu.h"

#include <algorithm>
#include <functional>
#include <optional>
#include <span>
#include <utility>
#include <variant>

namespace psx::present {
namespace {

using Corners = std::span<const RecordVertex>;

constexpr int kScreenLow = -1024;
constexpr int kScreenHigh = 1023;
constexpr std::uint64_t kLasting = 10; // logic frames in a row

const char *name(PictureFault fault) {
  switch (fault) {
  case PictureFault::NoPlace:
    return "no place (shakes)";
  case PictureFault::NoDepth:
    return "no depth (texture bends)";
  case PictureFault::TooNear:
    return "corner too near to project";
  case PictureFault::AtLimit:
    return "corner at a screen limit";
  case PictureFault::Displaced:
    return "corner not where it was projected";
  }
  return "?";
}

bool upright(Corners corners) {
  return corners.size() == 4 && corners[0].x == corners[2].x && corners[1].x == corners[3].x &&
         corners[0].y == corners[1].y && corners[2].y == corners[3].y;
}

bool hasNoPlace(const RecordVertex &corner) {
  return corner.focal == 0.0f && corner.depth == 0.0f && corner.subX == 0.0f && corner.subY == 0.0f && !corner.placed;
}

bool tooNear(const RecordVertex &corner) {
  return corner.focal > 0.0f && !corner.projected();
}

bool displaced(const RecordVertex &corner) {
  return corner.depth > 0.0f && corner.focal == 0.0f && corner.subX == 0.0f && corner.subY == 0.0f && !corner.placed;
}

bool atLimit(const RecordVertex &corner, const RecordDrawState &state) {
  const auto limit = [](int word) {
    return word <= kScreenLow || word >= kScreenHigh;
  };
  return corner.projected() && !corner.beyondWord() &&
         (limit(corner.x - state.offsetX) || limit(corner.y - state.offsetY));
}

std::optional<PictureFault> faultOf(const DrawPrimitive &primitive, Corners corners) {
  if (std::ranges::any_of(corners, hasNoPlace)) {
    return upright(corners) ? std::nullopt : std::optional(PictureFault::NoPlace);
  }
  if (std::ranges::any_of(corners, tooNear)) {
    return PictureFault::TooNear;
  }
  if (std::ranges::any_of(corners, [&](const RecordVertex &corner) {
        return atLimit(corner, primitive.state);
      })) {
    return PictureFault::AtLimit;
  }
  if (std::ranges::any_of(corners, displaced)) {
    return PictureFault::Displaced;
  }
  if (primitive.textured && std::ranges::any_of(corners, [](const RecordVertex &corner) {
        return corner.depth == 0.0f;
      })) {
    return PictureFault::NoDepth;
  }
  return std::nullopt;
}

// The polygon's box inside its draw area, relative to that area.
std::array<int, 4> shownBox(const DrawPrimitive &primitive, Corners corners) {
  const auto [left, right] = std::ranges::minmax_element(corners, {}, &RecordVertex::x);
  const auto [top, bottom] = std::ranges::minmax_element(corners, {}, &RecordVertex::y);
  const RecordDrawState &state = primitive.state;
  return {std::max(left->x, state.clipX0) - state.clipX0,
          std::max(top->y, state.clipY0) - state.clipY0,
          std::min(right->x, state.clipX1) - state.clipX0,
          std::min(bottom->y, state.clipY1) - state.clipY0};
}

std::uint32_t writerOf(const Core &core, const DrawPrimitive &primitive) {
  const GuestWriter *writer = core.owners.writer(primitive.owner);
  if (writer == nullptr) {
    return primitive.site;
  }
  return writer->function != 0 ? writer->function : writer->blockPc;
}

} // namespace

void PictureWarnings::look(Core &core, const FrameRecord &record) {
  if (!kPictureChannel) {
    return;
  }
  ++frames_;
  const std::uint64_t screen = core.runtime.debugMenu().screenKey(core);
  for (const RecordEntry &entry : record.entries()) {
    const DrawPrimitive *primitive = std::get_if<DrawPrimitive>(&entry);
    if (primitive == nullptr || primitive->kind != PrimitiveKind::Polygon) {
      continue;
    }
    const Corners corners(primitive->vertices.data(), static_cast<std::size_t>(primitive->vertexCount));
    const std::optional<PictureFault> fault = faultOf(*primitive, corners);
    if (!fault) {
      continue;
    }
    const std::array<int, 4> box = shownBox(*primitive, corners);
    if (box[2] <= box[0] || box[3] <= box[1]) {
      continue;
    }
    const std::uint32_t writer = writerOf(core, *primitive);
    auto at = std::find_if(warnings_.begin(), warnings_.end(), [&](const PictureWarning &warning) {
      return warning.fault == *fault && warning.writer == writer && warning.screen == screen;
    });
    if (at == warnings_.end()) {
      at = warnings_.insert(at, {.fault = *fault, .writer = writer, .screen = screen});
    }
    const auto area = static_cast<std::uint64_t>(box[2] - box[0]) * static_cast<std::uint64_t>(box[3] - box[1]);
    if (at->last != frames_) {
      const bool goesOn = at->last + 1 == frames_ && at->run != 0;
      at->run = goesOn ? at->run + 1 : 1;
      at->last = frames_;
      if (!goesOn) {
        at->waitingPolygons = 0;
        at->waitingArea = 0;
      }
      if (at->run == kLasting) {
        at->frames += kLasting;
        at->polygons += std::exchange(at->waitingPolygons, 0);
        at->area += std::exchange(at->waitingArea, 0);
      } else if (at->run > kLasting) {
        ++at->frames;
      }
    }
    if (at->run < kLasting) {
      ++at->waitingPolygons;
      at->waitingArea += area;
      continue;
    }
    ++at->polygons;
    at->area += area;
    if (area > at->largest) {
      at->largest = area;
      at->sequence = record.sequence();
      at->packet = primitive->packet;
      at->box = box;
    }
  }
}

std::string PictureWarnings::describe(Core &core, std::size_t limit) const {
  std::vector<const PictureWarning *> order;
  order.reserve(warnings_.size());
  for (const PictureWarning &warning : warnings_) {
    if (warning.frames != 0) {
      order.push_back(&warning);
    }
  }
  std::ranges::sort(order, std::greater{}, &PictureWarning::area);
  std::string text = lucent::format("{} warning(s) in {} frame(s)", order.size(), frames_);
  order.resize(std::min(order.size(), limit));
  for (const PictureWarning *warning : order) {
    text += lucent::format("\n{}: 0x{:08X} on {}: {} polygons in {} frames, {} px a frame; largest in frame {}, "
                           "{},{} to {},{}, packet 0x{:08X}",
                           name(warning->fault),
                           warning->writer,
                           core.runtime.debugMenu().screenRoute(core, warning->screen),
                           warning->polygons,
                           warning->frames,
                           warning->area / warning->frames,
                           warning->sequence,
                           warning->box[0],
                           warning->box[1],
                           warning->box[2],
                           warning->box[3],
                           warning->packet);
  }
  return text;
}

void PictureWarnings::report(Core &core) const {
  constexpr std::size_t kLines = 40;
  if (frames_ != 0) {
    lucent::debug("picture", "run-end: {}", describe(core, kLines));
  }
}

} // namespace psx::present
