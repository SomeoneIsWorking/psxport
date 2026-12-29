#include "art_raster.h"

#include "vram_pixel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <utility>

namespace psx::present {
namespace {

constexpr int kChannels = 3;
// A corner's colour that leaves a texel as it is.
constexpr float kPlainColour = 128.0f;
constexpr float kWhite = 255.0f;
// The GPU keeps the upper five bits of an 8-bit channel, and those are shown as 0 to 255: 248 is white.
constexpr float kShownPerWritten = 255.0f / 248.0f;

// What runs across a triangle: 1 / depth, the colour, and the texel over the depth.
constexpr int kInverseDepth = 0;
constexpr int kColour = 1;
constexpr int kTexelU = 4;
constexpr int kTexelV = 5;
constexpr int kVarying = 6;
using Varying = std::array<float, kVarying>;

struct Point {
  float x = 0;
  float y = 0;
  Varying values{};
};

// Where the edge from `a` down to `b` crosses the row's middle.
float crossing(const Point &a, const Point &b, float y) {
  return a.x + ((b.x - a.x) * (y - a.y) / (b.y - a.y));
}

// The first pixel whose middle is at or past `at`.
int firstPixel(float at) {
  return static_cast<int>(std::ceil(at - 0.5f));
}

// The PSX blend formulas (psx-spx, semi-transparency) on 8-bit channels.
float blend(int mode, float behind, float front) {
  switch (mode) {
  case 0:
    return (behind + front) / 2;
  case 1:
    return behind + front;
  case 2:
    return behind - front;
  default:
    return behind + (front / 4);
  }
}

// A texel coordinate, kept within the triangle's own: a corner's texel is the last it shows.
int texelAt(float at, std::pair<float, float> range) {
  return static_cast<int>(std::clamp(at, range.first, range.second));
}

} // namespace

bool ArtRaster::draw(const ArtTriangle &triangle) {
  std::array<Point, 3> points;
  for (std::size_t i = 0; i < points.size(); ++i) {
    const ArtCorner &corner = triangle.corners[i];
    const float inverse = 1.0f / corner.depth;
    points[i] = {.x = corner.x * scaleX_,
                 .y = corner.y * scaleY_,
                 .values = {inverse,
                            static_cast<float>(corner.colour[0]),
                            static_cast<float>(corner.colour[1]),
                            static_cast<float>(corner.colour[2]),
                            static_cast<float>(corner.u) * inverse,
                            static_cast<float>(corner.v) * inverse}};
  }
  const auto [uMin, uMax] = std::minmax({triangle.corners[0].u, triangle.corners[1].u, triangle.corners[2].u});
  const auto [vMin, vMax] = std::minmax({triangle.corners[0].v, triangle.corners[1].v, triangle.corners[2].v});
  const std::pair<float, float> uRange(uMin, uMax);
  const std::pair<float, float> vRange(vMin, vMax);
  std::ranges::sort(points, {}, &Point::y);
  const auto &[top, middle, bottom] = points;
  const float area = ((middle.x - top.x) * (bottom.y - top.y)) - ((bottom.x - top.x) * (middle.y - top.y));
  if (area == 0.0f || !std::isfinite(area)) {
    return false;
  }
  // How each value changes along x and y.
  Varying alongX;
  Varying alongY;
  for (std::size_t i = 0; i < alongX.size(); ++i) {
    const float toMiddle = middle.values[i] - top.values[i];
    const float toBottom = bottom.values[i] - top.values[i];
    alongX[i] = ((toMiddle * (bottom.y - top.y)) - (toBottom * (middle.y - top.y))) / area;
    alongY[i] = ((toBottom * (middle.x - top.x)) - (toMiddle * (bottom.x - top.x))) / area;
  }
  const gpu::TexPage page = gpu::decodeTexPage(triangle.texPage);
  const gpu::VramPoint clut = gpu::decodeClut(triangle.clut);
  bool written = false;
  const int lastRow = std::min(firstPixel(bottom.y), picture_.height);
  for (int row = std::max(firstPixel(top.y), 0); row < lastRow; ++row) {
    const float y = static_cast<float>(row) + 0.5f;
    const float across = crossing(top, bottom, y);
    const float bent = y < middle.y ? crossing(top, middle, y) : crossing(middle, bottom, y);
    const int first = std::max(firstPixel(std::min(across, bent)), 0);
    const int last = std::min(firstPixel(std::max(across, bent)), picture_.width);
    if (first >= last) {
      continue;
    }
    Varying at;
    for (std::size_t i = 0; i < at.size(); ++i) {
      at[i] = top.values[i] + (alongX[i] * (static_cast<float>(first) + 0.5f - top.x)) + (alongY[i] * (y - top.y));
    }
    std::uint8_t *out = &picture_.rgba[((static_cast<std::size_t>(row) * picture_.width) + first) * 4];
    for (int column = first; column < last; ++column, out += 4) {
      std::array<float, kChannels> colour{at[kColour], at[kColour + 1], at[kColour + 2]};
      bool blended = triangle.blended;
      bool shown = true;
      if (triangle.textured) {
        const int u = texelAt(at[kTexelU] / at[kInverseDepth], uRange);
        const int v = texelAt(at[kTexelV] / at[kInverseDepth], vRange);
        const std::uint16_t texel = gpu::sampleTexel(vram_, page, clut, u, v);
        const gpu::VramPixel pixel = gpu::decodeVramPixel(texel);
        shown = texel != 0;
        blended = blended && pixel.mask;
        colour[0] *= static_cast<float>(gpu::scale5to8(pixel.red)) / kPlainColour;
        colour[1] *= static_cast<float>(gpu::scale5to8(pixel.green)) / kPlainColour;
        colour[2] *= static_cast<float>(gpu::scale5to8(pixel.blue)) / kPlainColour;
      } else {
        for (float &channel : colour) {
          channel *= kShownPerWritten;
        }
      }
      if (shown) {
        for (int channel = 0; channel < kChannels; ++channel) {
          const float front = std::min(colour[channel], kWhite);
          const float mixed = blended ? blend(page.blend, out[channel], front) : front;
          out[channel] = static_cast<std::uint8_t>(std::clamp(mixed, 0.0f, kWhite));
        }
        out[3] = 0xFF;
        written = true;
      }
      for (std::size_t i = 0; i < at.size(); ++i) {
        at[i] += alongX[i];
      }
    }
  }
  return written;
}

} // namespace psx::present
