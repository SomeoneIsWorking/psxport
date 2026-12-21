// record_entry_order.cpp — orderEntries. See record_entry_order.h.
#include "record_entry_order.h"

#include "record_geometry.h"

#include <algorithm>
#include <optional>
#include <variant>

namespace psx::gpu {
namespace {

// An entry that ends a flame's search where it reaches the flame's bounds: none for every bound.
struct Barrier {
  std::uint32_t index = 0;
  std::optional<RecordRect> bounds;
};

struct Writer {
  std::uint32_t index = 0;
  RecordRect bounds;
};

// An opaque polygon that writes no depth, all of it at known depths: what it covers is hidden by draw order alone.
struct Cover {
  std::uint32_t index = 0;
  RecordRect bounds;
  float farthest = 0.0f; // view units
};

struct Move {
  std::uint32_t after = 0;
  std::uint32_t flame = 0; // the FlameShade; its polygon follows it
};

// A polygon with every vertex at a known depth.
bool placed(const present::DrawPrimitive &primitive) {
  if (primitive.kind != present::PrimitiveKind::Polygon || primitive.vertexCount < 3) {
    return false;
  }
  return std::all_of(primitive.vertices.begin(), primitive.vertices.begin() + primitive.vertexCount, [](const auto &v) {
    return v.depth > 0.0f;
  });
}

float farthestDepth(const present::DrawPrimitive &primitive) {
  float farthest = 0.0f;
  for (int v = 0; v < primitive.vertexCount; ++v) {
    farthest = std::max(farthest, primitive.vertices.at(static_cast<std::size_t>(v)).depth);
  }
  return farthest;
}

float nearestDepth(const present::DrawPrimitive &primitive) {
  float nearest = primitive.vertices[0].depth;
  for (int v = 1; v < primitive.vertexCount; ++v) {
    nearest = std::min(nearest, primitive.vertices.at(static_cast<std::size_t>(v)).depth);
  }
  return nearest;
}

} // namespace

bool flameTests(const present::DrawPrimitive &primitive) {
  return placed(primitive);
}

void orderEntries(std::span<const present::RecordEntry> entries,
                  const present::DepthTest *test,
                  std::vector<std::uint32_t> &order) {
  order.clear();
  if (test == nullptr || std::ranges::none_of(entries, [](const present::RecordEntry &entry) {
        return std::holds_alternative<present::FlameShade>(entry);
      })) {
    return;
  }
  std::vector<Writer> writers;
  std::vector<Cover> covers;
  std::vector<Barrier> barriers;
  // Polygons a SkyShade or CoverScene claims draw as no depth writer of their own.
  std::uint32_t skyLeft = 0;
  std::uint32_t coverLeft = 0;
  for (std::uint32_t i = 0; i < entries.size(); ++i) {
    const present::RecordEntry &entry = entries[i];
    if (const auto *shade = std::get_if<present::SkyShade>(&entry)) {
      skyLeft = shade->polygons;
    } else if (const auto *cover = std::get_if<present::CoverScene>(&entry)) {
      coverLeft = cover->groups;
    } else if (const auto *primitive = std::get_if<present::DrawPrimitive>(&entry)) {
      if (primitive->ui) {
        barriers.push_back({.index = i, .bounds = std::nullopt});
      }
      if (primitive->kind != present::PrimitiveKind::Polygon) {
        continue;
      }
      if (coverLeft > 0) {
        --coverLeft;
      } else if (skyLeft > 0) {
        --skyLeft;
      } else if (test->tests(*primitive)) {
        writers.push_back({.index = i, .bounds = drawBounds(*primitive)});
      } else if (!primitive->semiTransparent && placed(*primitive)) {
        covers.push_back({.index = i, .bounds = drawBounds(*primitive), .farthest = farthestDepth(*primitive)});
      }
    } else if (const auto *recolour = std::get_if<present::Recolour>(&entry)) {
      barriers.push_back(
          {.index = i, .bounds = clampedVramRect({recolour->x, recolour->y, recolour->width, recolour->height})});
    } else if (std::holds_alternative<present::ReadBackTexture>(entry)) {
      barriers.push_back({.index = i, .bounds = std::nullopt});
    } else if (const std::optional<RecordRect> written = entryWrittenRect(entry)) {
      barriers.push_back({.index = i, .bounds = written});
    }
  }
  std::vector<Move> moves;
  for (std::uint32_t i = 0; i + 1 < entries.size(); ++i) {
    const auto *polygon = std::get_if<present::DrawPrimitive>(&entries[i + 1]);
    if (!std::holds_alternative<present::FlameShade>(entries[i]) || polygon == nullptr || !flameTests(*polygon)) {
      continue;
    }
    const RecordRect bounds = drawBounds(*polygon);
    const auto barrier = std::ranges::find_if(barriers, [&](const Barrier &each) {
      return each.index > i + 1 && (!each.bounds || rectsOverlap(*each.bounds, bounds));
    });
    // A cover wholly nearer than the fire hides it only if it is drawn after it.
    const float depth = nearestDepth(*polygon);
    const auto cover = std::ranges::find_if(covers, [&](const Cover &each) {
      return each.index > i + 1 && each.farthest < depth && rectsOverlap(each.bounds, bounds);
    });
    const std::uint32_t limit =
        std::min(barrier != barriers.end() ? barrier->index : static_cast<std::uint32_t>(entries.size()),
                 cover != covers.end() ? cover->index : static_cast<std::uint32_t>(entries.size()));
    std::optional<std::uint32_t> last;
    for (const Writer &writer : writers) {
      if (writer.index > i + 1 && writer.index < limit && rectsOverlap(writer.bounds, bounds)) {
        last = writer.index;
      }
    }
    if (last) {
      moves.push_back({.after = *last, .flame = i});
    }
  }
  if (moves.empty()) {
    return;
  }
  std::ranges::stable_sort(moves, {}, &Move::after);
  order.reserve(entries.size());
  auto next = moves.begin();
  for (std::uint32_t i = 0; i < entries.size(); ++i) {
    const bool moved = std::ranges::any_of(moves, [i](const Move &move) {
      return i == move.flame || i == move.flame + 1;
    });
    if (!moved) {
      order.push_back(i);
    }
    for (; next != moves.end() && next->after == i; ++next) {
      order.push_back(next->flame);
      order.push_back(next->flame + 1);
    }
  }
}

} // namespace psx::gpu
