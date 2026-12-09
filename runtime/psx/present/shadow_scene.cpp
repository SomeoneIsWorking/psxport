// shadow_scene.cpp — ShadowScenes. See shadow_scene.h.
#include "shadow_scene.h"

#include <algorithm>
#include <memory>
#include <utility>
#include <variant>

namespace psx::present {

void ShadowScenes::place(ShadowPlacement placement) {
  if (!current_) {
    return;
  }
  if (ShadowScene *scene = ring_.edit(*current_)) {
    scene->placed.push_back(std::move(placement));
  }
}

std::vector<ShadowCaster> shadowCasters(std::span<const RecordEntry> entries) {
  std::vector<ShadowCaster> casters;
  for (const RecordEntry &entry : entries) {
    const auto *primitive = std::get_if<DrawPrimitive>(&entry);
    if (primitive == nullptr || primitive->kind != PrimitiveKind::Polygon || primitive->semiTransparent ||
        primitive->vertexCount < 3) {
      continue;
    }
    const auto count = static_cast<std::size_t>(primitive->vertexCount);
    const auto first = primitive->vertices.begin();
    if (std::any_of(first, first + static_cast<std::ptrdiff_t>(count), [](const RecordVertex &v) {
          return v.depth + v.nearer <= 0.0F;
        })) {
      continue;
    }
    const auto triangle = [&](std::size_t a, std::size_t b, std::size_t c) {
      ShadowCaster caster;
      const std::array<std::size_t, 3> corners{a, b, c};
      for (std::size_t n = 0; n < corners.size(); ++n) {
        const RecordVertex &v = primitive->vertices.at(corners[n]);
        caster.x.at(n) = static_cast<float>(v.x - primitive->state.offsetX) + v.subX;
        caster.y.at(n) = static_cast<float>(v.y - primitive->state.offsetY) + v.subY;
        caster.z.at(n) = v.depth + v.nearer;
      }
      casters.push_back(caster);
    };
    triangle(0, 1, 2);
    if (count == 4) {
      triangle(1, 3, 2);
    }
  }
  return casters;
}

} // namespace psx::present
