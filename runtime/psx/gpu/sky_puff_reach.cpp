// sky_puff_reach.cpp — SkyPuffReach. See sky_puff_reach.h.
#include "sky_puff_reach.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace psx::gpu {
namespace {

// The bounding sphere is taken this much larger, and by this share of its distance, than the shader's: the view's
// rotation is orthonormal only to the GTE's 12 fraction bits, and the shader's test rounds.
constexpr double kRadiusSlack = 1.01;
constexpr double kDistanceSlack = 0.002;
// Native pixels a bin range is widened by.
constexpr double kPixelSlack = 1.0;
constexpr int kMiddleBin = kRecordSkyBins / 2;

struct Range {
  std::size_t first, last;
};

// The bin of screen coordinate `at` (native pixels from the view's centre).
std::size_t binOf(double at) {
  const double bin = std::floor(at / kRecordSkyBinPixels) + kMiddleBin;
  return static_cast<std::size_t>(std::clamp(bin, 0.0, static_cast<double>(kRecordSkyBins - 1)));
}

// A sphere in the plane of one screen axis and the view: its centre along each, and its radius.
struct Circle {
  double across, ahead, radius;
};

// The bins along that axis whose rays may meet it: between the two lines through the eye that touch it.
std::optional<Range> reach(const Circle &circle, double focal) {
  const auto [across, ahead, radius] = circle;
  if (ahead <= -radius) {
    return std::nullopt;
  }
  if (ahead <= radius) {
    return Range{0, kRecordSkyBins - 1};
  }
  const double root = radius * std::sqrt(across * across + ahead * ahead - radius * radius);
  const double under = ahead * ahead - radius * radius;
  return Range{binOf(focal * (across * ahead - root) / under - kPixelSlack),
               binOf(focal * (across * ahead + root) / under + kPixelSlack)};
}

} // namespace

void SkyPuffReach::mark(const present::SkyShade &shade, const present::SkyScene &scene, RecordSkyBins &bins) {
  for (std::size_t i = 0; i < scene.puffs.size(); ++i) {
    const std::array<float, 4> &puff = scene.puffs.at(i);
    if (puff[3] == static_cast<float>(present::SkyScene::kNone)) {
      continue;
    }
    const auto [base, height, width, seed] = scene.slots.at(i);
    // record.frag's puffHit: about the middle of the puff's height.
    const std::array<double, 3> from{
        puff[0] - shade.eye[0], base + 0.5 * height - shade.eye[1], puff[1] - shade.eye[2]};
    std::array<double, 3> view{};
    for (std::size_t c = 0; c < view.size(); ++c) {
      view.at(c) = shade.view.at(c) * from[0] + shade.view.at(3 + c) * from[1] + shade.view.at(6 + c) * from[2];
    }
    const double radius = kRadiusSlack * height * (std::hypot(0.5 * width, 0.5) + kRecordSkyPuffRim / 100.0) +
                          kDistanceSlack * std::hypot(from[0], from[1], from[2]);
    const std::optional<Range> columns = reach({.across = view[0], .ahead = view[2], .radius = radius}, shade.focal);
    const std::optional<Range> rows = reach({.across = view[1], .ahead = view[2], .radius = radius}, shade.focal);
    if (!columns || !rows) {
      continue;
    }
    const std::size_t word = i / 32;
    const std::uint32_t bit = 1u << (i % 32);
    for (std::size_t bin = columns->first; bin <= columns->last; ++bin) {
      bins.at(bin).at(word) |= bit;
    }
    for (std::size_t bin = rows->first; bin <= rows->last; ++bin) {
      bins.at(bin).at(2 + word) |= bit;
    }
  }
}

} // namespace psx::gpu
