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

// An opaque primitive: drawn after a flame, it hides it.
struct Cover {
  std::uint32_t index = 0;
  RecordRect bounds;
  float farthest = 0.0f; // view units; 0 when its depths are not known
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

// Where the flame `polygon` bounds stands: its polygon is tested nearer than that (RecordVertex::nearer), so the
// surface it burns against does not hide it.
float flameDepth(const present::DrawPrimitive &polygon) {
  float nearest = polygon.vertices[0].depth + polygon.vertices[0].nearer;
  for (int v = 1; v < polygon.vertexCount; ++v) {
    const present::RecordVertex &vertex = polygon.vertices.at(static_cast<std::size_t>(v));
    nearest = std::min(nearest, vertex.depth + vertex.nearer);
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
  const auto firstFlame = std::ranges::find_if(entries, [](const present::RecordEntry &entry) {
    return std::holds_alternative<present::FlameShade>(entry);
  });
  if (test == nullptr || firstFlame == entries.end()) {
    return;
  }
  const auto first = static_cast<std::uint32_t>(firstFlame - entries.begin());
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
      coverLeft = cover->templates;
    } else if (const auto *primitive = std::get_if<present::DrawPrimitive>(&entry)) {
      if (primitive->ui) {
        barriers.push_back({.index = i, .bounds = std::nullopt});
      }
      if (primitive->kind == present::PrimitiveKind::Polygon && (coverLeft > 0 || skyLeft > 0)) {
        --(coverLeft > 0 ? coverLeft : skyLeft);
        continue;
      }
      if (primitive->semiTransparent || i < first) {
        continue;
      }
      const RecordRect bounds = drawBounds(*primitive);
      covers.push_back(
          {.index = i, .bounds = bounds, .farthest = placed(*primitive) ? farthestDepth(*primitive) : 0.0f});
      if (test->tests(*primitive)) {
        writers.push_back({.index = i, .bounds = bounds});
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
    // What stands wholly nearer than the fire, a depth writer or not, stays drawn after it: the depth the fire is
    // tested at lies nearer than the fire, so the test alone would leave it over what stands just in front of it.
    const float depth = flameDepth(*polygon);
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
