// record_raster_setup.cpp — the console's polygon, sprite, line and transfer rules, producing RecordPlan work.
#include "record_raster_setup.h"

#include "record_entry_order.h"

#include "record_raster_regions.h"
#include "sky_puff_lobes.h"
#include "sky_puff_reach.h"
#include "sky_shade_words.h"

#include <lucent/log.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iterator>
#include <limits>
#include <optional>
#include <utility>
#include <variant>

namespace psx::gpu {
namespace {

// Two signed halfwords in an op word: x in the low half, y in the high.
std::uint32_t halves(int x, int y) {
  return (static_cast<std::uint32_t>(x) & 0xFFFFu) | (static_cast<std::uint32_t>(y) << 16u);
}

using present::DrawPrimitive;
using present::FrameRecord;
using present::PrimitiveKind;
using present::RecordDrawState;

// Two's-complement wrap of `value` into [-half, half).
std::int64_t wrapSigned(std::int64_t value, std::int64_t half) {
  if (value >= -half && value < half) {
    return value;
  }
  const std::int64_t range = half * 2;
  std::int64_t wrapped = (value + half) % range;
  if (wrapped < 0) {
    wrapped += range;
  }
  return wrapped - half;
}

struct TriVertex {
  std::int32_t x = 0;
  std::int32_t y = 0;
  std::int32_t u = 0;
  std::int32_t v = 0;
  std::int32_t r = 0;
  std::int32_t g = 0;
  std::int32_t b = 0;
  // The texel fraction past u and v (RecordVertex::subU/subV).
  float fu = 0.0f;
  float fv = 0.0f;
};

// The native draw area, with a draw area below VRAM row 511 clipped there.
struct Clip {
  int x0 = 0;
  int y0 = 0;
  int x1 = 0;
  int y1 = 0;
};

Clip nativeClip(const RecordDrawState &state) {
  return Clip{state.clipX0, state.clipY0, state.clipX1, std::min(state.clipY1, kVramHeight - 1)};
}

// An inclusive texel coordinate range, or the whole axis.
struct TexelRange {
  int low = 256;
  int high = -1;
  void cover(int texel) {
    low = std::min(low, texel);
    high = std::max(high, texel);
  }
  void all() {
    low = 0;
    high = 255;
  }
  bool empty() const {
    return high < low;
  }
};

// The clip one plane draws a primitive with, in VRAM-space native pixels, inclusive.
struct PlaneClip {
  int plane = 0;
  Clip clip;
};
// The image, then each margin canvas's two margins.
using PlaneClips = FixedList<PlaneClip, 1 + 2 * kRecordMaxCanvases>;

// Twice the signed area `a` x `b` spans over the triangle: for `x`, `y` its screen area, for `u`, `v` its texture's.
std::int64_t cross(const TriVertex t[3], std::int32_t TriVertex::*a, std::int32_t TriVertex::*b) {
  return static_cast<std::int64_t>(t[1].*a - t[0].*a) * (t[2].*b - t[0].*b) -
         static_cast<std::int64_t>(t[2].*a - t[0].*a) * (t[1].*b - t[0].*b);
}

// A channel's slope across the triangle's screen plane (Cramer's rule), as numerators over cross(t, x, y): exact.
struct Gradient {
  std::int64_t x = 0;
  std::int64_t y = 0;
};

Gradient gradient(const TriVertex t[3], std::int32_t TriVertex::*channel) {
  return Gradient{cross(t, channel, &TriVertex::y), cross(t, &TriVertex::x, channel)};
}

// A triangle drawn at scale samples each target pixel at its centre, and so does not repeat the console's pick of one
// texel per native pixel where a texture runs backwards: a mirrored blit (u or v falling along one screen axis and
// level along the other) moves that interpolant to the far side of its texel (`offU`/`offV`; a quad's two triangles
// share it). This is an upscaling convention from parallel-psx, not console behaviour; at native scale it moves
// nothing (addTriangle).
void mirroredTexels(TriVertex t[3], int scale, bool &offU, bool &offV) {
  const std::int64_t area = cross(t, &TriVertex::x, &TriVertex::y);
  if (area == 0 || cross(t, &TriVertex::u, &TriVertex::v) == 0) {
    return;
  }
  const auto falling = [&](std::int64_t slope) {
    return area > 0 ? slope < 0 : slope > 0;
  };
  const auto mirrored = [&](const Gradient &g) {
    return (falling(g.x) && g.y == 0) || (falling(g.y) && g.x == 0);
  };
  const Gradient u = gradient(t, &TriVertex::u);
  const Gradient v = gradient(t, &TriVertex::v);
  offU = offU || mirrored(u);
  offV = offV || mirrored(v);
  // A triangle one native row tall, its v level across and falling down it: its lower row takes the upper row's v
  // less one, so a sprite drawn from such strips (Wild Arms 2's overworld forest) keeps its rows.
  const int top = std::min({t[0].y, t[1].y, t[2].y});
  const int bottom = std::max({t[0].y, t[1].y, t[2].y});
  const bool sharedRow = t[0].y == t[1].y || t[1].y == t[2].y || t[2].y == t[0].y;
  if (v.x != 0 || !falling(v.y) || !sharedRow || bottom - top != scale) {
    return;
  }
  const TriVertex &upper = t[0].y == top ? t[0] : t[1].y == top ? t[1] : t[2];
  const std::int32_t lowerV = upper.v - 1;
  for (int i = 0; i < 3; i++) {
    if (t[i].y != top) {
      t[i].v = lowerV;
    }
  }
}

// Target pixels a vertex's place lies past its whole pixel, truncated as the GTE truncates; native scale keeps the
// guest's pixel.
std::int32_t placeOffset(float sub, int scale) {
  return scale == 1 ? 0 : static_cast<std::int32_t>(floorWhole(sub * static_cast<float>(scale)));
}

std::int32_t scaledCoordinate(int whole, float sub, int scale) {
  return whole * scale + placeOffset(sub, scale);
}

bool insideVram(const RecordRect &rect) {
  return rect.x0 >= 0 && rect.y0 >= 0 && rect.x1 <= kVramWidth && rect.y1 <= kVramHeight;
}

TriVertex scaledVertex(const present::RecordVertex &vertex, int scale) {
  return TriVertex{scaledCoordinate(vertex.x, vertex.subX, scale),
                   scaledCoordinate(vertex.y, vertex.subY, scale),
                   vertex.u,
                   vertex.v,
                   vertex.r,
                   vertex.g,
                   vertex.b,
                   vertex.subU,
                   vertex.subV};
}

// A line's step along one axis in 32.32 fixed point: its delta over the step count, rounded away from zero.
std::int64_t lineStep(std::int64_t delta, std::int32_t steps) {
  const auto fixed = static_cast<std::int64_t>(static_cast<std::uint64_t>(delta) << 32);
  const std::int64_t magnitude = (std::llabs(fixed) + steps - 1) / steps;
  return fixed < 0 ? -magnitude : magnitude;
}

// psx-spx GPU "Render Polygon Commands": a polygon with two vertices 1024 or more columns, or 512 or more rows, apart
// is not drawn. `s` target pixels a native pixel.
bool withinVramSpan(const TriVertex input[3], int s) {
  const auto spanY = static_cast<std::int64_t>(kVramHeight) * s;
  const auto spanX = static_cast<std::int64_t>(kVramWidth) * s;
  for (int a = 0; a < 3; a++) {
    const TriVertex &p = input[a];
    const TriVertex &q = input[(a + 1) % 3];
    if (std::llabs(static_cast<long long>(q.y) - p.y) >= spanY ||
        std::llabs(static_cast<long long>(q.x) - p.x) >= spanX) {
      return false;
    }
  }
  return true;
}

// The vertex a triangle's interpolants start from, and its doubled area (cross(x, y)), when it covers anything.
struct TriangleFrame {
  TriVertex anchor;
  std::int64_t area = 0;
};

// The console starts every interpolant at the leftmost vertex. A tie between two goes to the next one round the
// triangle (1 over 0, 2 over 1, 0 over 2), a tie of all three to vertex 2 (bench.py check).
std::optional<TriangleFrame> frameTriangle(const TriVertex t[3]) {
  const std::int64_t area = cross(t, &TriVertex::x, &TriVertex::y);
  if (area == 0) {
    return std::nullopt;
  }
  const int left = std::min({t[0].x, t[1].x, t[2].x});
  const bool at[3] = {t[0].x == left, t[1].x == left, t[2].x == left};
  int anchor = at[2] ? 2 : at[1] ? 1 : 0;
  if (at[0] && at[2] && !at[1]) {
    anchor = 0;
  }
  return TriangleFrame{t[anchor], area};
}

// A triangle's colour or texel interpolant as a plane over VRAM-space target coordinates, in channel units. At the
// pixel centre (x + 0.5, y + 0.5) it is the console's value at pixel (x, y), which the hardware's interpolation then
// gives.
struct Interpolant {
  double at = 0.0; // the value at (0, 0)
  double dx = 0.0;
  double dy = 0.0;

  double operator()(double x, double y) const {
    return at + dx * x + dy * y;
  }
  // Its value everywhere: `at` plus zero slopes is `at`, as `at` is never -0 (setupChannel).
  bool level() const {
    return dx == 0.0 && dy == 0.0;
  }
};

// A colour plane's value in 2^-25 channel units, where every one of its values at whole target pixels lies exactly.
inline constexpr int kFixedBits = 25;

// One of a triangle's colour or texel channels: its 8.24 fixed point steps a target pixel right and down. A texel
// channel keeps its value at VRAM-space target (0, 0), wrapped, and its plane; a colour channel, which has no fraction,
// keeps its plane's value at (0, 0) as `fixed` (kFixedBits), exact there, and its vertices' own values.
struct ChannelSetup {
  std::uint32_t dx = 0;
  std::uint32_t dy = 0;
  std::uint32_t origin = 0;
  Interpolant plane;
  std::int64_t fixed = 0;
  std::array<double, 3> vertices{};
};

// A triangle's vertices 1 and 2 less vertex 0, and its doubled area: what its channels' slopes are taken over.
struct ChannelFrame {
  std::int32_t x1 = 0;
  std::int32_t y1 = 0;
  std::int32_t x2 = 0;
  std::int32_t y2 = 0;
  std::int64_t area = 0;
};

// The channel `Value` (plus `Fraction`, a host model's texel fraction, when it has one) of `t`, starting from
// `anchor`'s, biased by `bias` 1/4096 steps; `interpolated` false keeps it level. Its slopes keep 12 fraction bits,
// truncated toward zero (bench.py check).
template <std::int32_t TriVertex::*Value, float TriVertex::*Fraction = nullptr>
ChannelSetup setupChannel(
    const TriVertex t[3], const ChannelFrame &frame, const TriVertex &anchor, std::uint32_t bias, bool interpolated) {
  constexpr double kStep = 1.0 / 16777216.0;
  ChannelSetup channel;
  const std::int32_t start = anchor.*Value;
  const double biased = static_cast<double>(bias) / 4096.0;
  if constexpr (Fraction == nullptr) {
    channel.vertices = {t[0].*Value + biased, t[1].*Value + biased, t[2].*Value + biased};
  }
  if (!interpolated) {
    // What the general form below gives at zero slopes.
    if constexpr (Fraction != nullptr) {
      channel.plane = {start + biased, 0.0, 0.0};
      channel.origin = (static_cast<std::uint32_t>(start) << 24) + (bias << 12);
    } else {
      channel.fixed = (std::int64_t{start} << kFixedBits) + (std::int64_t{bias} << (kFixedBits - 12));
    }
    return channel;
  }
  // The console's own vertices never carry a fraction.
  bool sub = false;
  if constexpr (Fraction != nullptr) {
    sub = t[0].*Fraction != 0.0f || t[1].*Fraction != 0.0f || t[2].*Fraction != 0.0f;
  }
  if (sub) {
    const auto at = [&](int v) {
      double value = static_cast<double>(t[v].*Value);
      if constexpr (Fraction != nullptr) {
        value += static_cast<double>(t[v].*Fraction);
      }
      return value;
    };
    const double gx = (at(1) - at(0)) * static_cast<double>(frame.y2) - (at(2) - at(0)) * static_cast<double>(frame.y1);
    const double gy = static_cast<double>(frame.x1) * (at(2) - at(0)) - static_cast<double>(frame.x2) * (at(1) - at(0));
    const auto area = static_cast<double>(frame.area);
    // A conversion truncates toward zero.
    channel.dx = static_cast<std::uint32_t>(static_cast<std::int64_t>(gx * 4096.0 / area)) << 12;
    channel.dy = static_cast<std::uint32_t>(static_cast<std::int64_t>(gy * 4096.0 / area)) << 12;
  } else {
    // Cramer's rule over the screen area, exact.
    const std::int64_t d1 = t[1].*Value - t[0].*Value;
    const std::int64_t d2 = t[2].*Value - t[0].*Value;
    const std::int64_t gx = d1 * frame.y2 - d2 * frame.y1;
    const std::int64_t gy = frame.x1 * d2 - frame.x2 * d1;
    channel.dx = static_cast<std::uint32_t>(gx * 4096 / frame.area) << 12;
    channel.dy = static_cast<std::uint32_t>(gy * 4096 / frame.area) << 12;
  }
  if constexpr (Fraction == nullptr) {
    // The plane below in 2^-25 units: start and the bias are whole there, and so are dx and dy times (2 anchor + 1).
    channel.fixed = (std::int64_t{start} << kFixedBits) + (std::int64_t{bias} << (kFixedBits - 12)) -
                    std::int64_t{static_cast<std::int32_t>(channel.dx)} * (2 * std::int64_t{anchor.x} + 1) -
                    std::int64_t{static_cast<std::int32_t>(channel.dy)} * (2 * std::int64_t{anchor.y} + 1);
    return channel;
  }
  double startAt = 0.0;
  if constexpr (Fraction != nullptr) {
    startAt = sub ? static_cast<double>(anchor.*Fraction) : 0.0;
  }
  const double dx = static_cast<std::int32_t>(channel.dx) * kStep;
  const double dy = static_cast<std::int32_t>(channel.dy) * kStep;
  // As a plane it lies half a pixel up and left, where the hardware samples.
  const double at = start + startAt + biased;
  channel.plane = {at - dx * (anchor.x + 0.5) - dy * (anchor.y + 0.5), dx, dy};
  channel.origin = (static_cast<std::uint32_t>(start) << 24) +
                   static_cast<std::uint32_t>(sub ? floorWhole(startAt * 16777216.0) : 0) + (bias << 12) -
                   channel.dx * static_cast<std::uint32_t>(anchor.x) -
                   channel.dy * static_cast<std::uint32_t>(anchor.y);
  return channel;
}

// A clipped triangle's corner, VRAM-space target pixels.
struct ClipPoint {
  double x = 0.0;
  double y = 0.0;
};
// A triangle cut by the four sides of a rect gains at most one corner a side.
using ClipPolygon = std::array<ClipPoint, 7>;

// The first `count` corners of `polygon` cut to x0 <= x <= x1, y0 <= y <= y1 (Sutherland-Hodgman); the count left, 0
// when nothing with area is.
int clipPolygon(ClipPolygon &polygon, int count, double x0, double y0, double x1, double y1) {
  const double bounds[4] = {x0, x1, y0, y1};
  ClipPolygon cut;
  for (int side = 0; side < 4 && count >= 3; side++) {
    const double bound = bounds[side];
    const bool vertical = side < 2;
    const bool low = (side & 1) == 0;
    const auto inside = [&](const ClipPoint &p) {
      const double at = vertical ? p.x : p.y;
      return low ? at >= bound : at <= bound;
    };
    // A side every corner lies inside would keep them all, in order.
    if (std::all_of(polygon.begin(), polygon.begin() + count, inside)) {
      continue;
    }
    int kept = 0;
    for (int i = 0; i < count; i++) {
      const ClipPoint &a = polygon[static_cast<std::size_t>(i)];
      const ClipPoint &b = polygon[static_cast<std::size_t>(i + 1 == count ? 0 : i + 1)];
      const bool aInside = inside(a);
      if (aInside) {
        cut[static_cast<std::size_t>(kept++)] = a;
      }
      if (aInside != inside(b)) {
        const double t = vertical ? (bound - a.x) / (b.x - a.x) : (bound - a.y) / (b.y - a.y);
        cut[static_cast<std::size_t>(kept++)] =
            vertical ? ClipPoint{bound, a.y + (b.y - a.y) * t} : ClipPoint{a.x + (b.x - a.x) * t, bound};
      }
    }
    std::copy_n(cut.begin(), kept, polygon.begin());
    count = kept;
  }
  return count >= 3 ? count : 0;
}

// A triangle's colour channels as a RecordShape stores them, from their values at interpolant pixel (x, y): the
// console's sums, exact in 2^-12 channel units, since its fixed values and steps have no lower bits there.
std::array<std::array<std::uint32_t, 2>, 3> colourPlanes(const ChannelSetup *channels, std::int64_t x, std::int64_t y) {
  constexpr std::uint32_t kMask = (1u << kColourPlaneBits) - 1u;
  std::array<std::array<std::uint32_t, 2>, 3> planes{};
  for (std::size_t c = 0; c < 3; c++) {
    const std::int64_t dx = static_cast<std::int32_t>(channels[c].dx);
    const std::int64_t dy = static_cast<std::int32_t>(channels[c].dy);
    const std::int64_t value = (channels[c].fixed + dx * (2 * x + 1) + dy * (2 * y + 1)) >> (kFixedBits - 12);
    const auto at = static_cast<std::uint32_t>(value - (std::int64_t{kColourFloor} << 12)) & kMask;
    const auto right = static_cast<std::uint32_t>(dx >> 12) & kMask;
    const auto down = static_cast<std::uint32_t>(dy >> 12) & kMask;
    planes.at(c) = {at | (right << kColourPlaneBits),
                    (right >> (32 - kColourPlaneBits)) | (down << (2 * kColourPlaneBits - 32))};
  }
  return planes;
}

// A perspective-correct triangle's colour channels as a RecordShape stores them: the values at its corners, packed as
// colourPlanes packs a value and two steps.
std::array<std::uint32_t, 2> cornerColours(const std::array<double, 3> &values) {
  std::array<std::uint32_t, 3> at{};
  for (std::size_t k = 0; k < 3; k++) {
    at.at(k) = static_cast<std::uint32_t>(std::clamp(values.at(k), 0.0, 256.0) * 4096.0);
  }
  return {at[0] | (at[1] << kColourPlaneBits),
          (at[1] >> (32 - kColourPlaneBits)) | (at[2] << (2 * kColourPlaneBits - 32))};
}

// Whether a drawn op blends with or tests the pixels under it.
bool opReadsDestination(const RecordOp &op) {
  return (op[kOpFlags] & (kOpSemi | kOpMaskCheck)) != 0u;
}

bool containsRect(const RecordRect &outer, const RecordRect &inner) {
  return outer.x0 <= inner.x0 && inner.x1 <= outer.x1 && outer.y0 <= inner.y0 && inner.y1 <= outer.y1;
}

// How a primitive reads the read-back capture, or a canvas plane: the pixel it shows minus its own pixel, VRAM-space.
struct ReadBackShift {
  int x = 0;
  int y = 0;
  RecordRect captured; // the pixels the source holds
  std::uint32_t weights = 0;
  int plane = 0;   // the canvas plane sampled, 0 for the capture
  int originX = 0; // VRAM-space position of the source texture's pixel (0, 0)
  int originY = 0;
  RecordRect buffer;  // a canvas's buffer, whose columns are read from the VRAM image
  RecordRect sampled; // a canvas's pixels the primitive or its margins may read, VRAM space
};

// Whether the triangle's vertices lie equally nearer than their depth, so its true depth is a plane on screen too.
bool sharesNearer(const DrawPrimitive &primitive, int firstVertex) {
  const auto first = static_cast<std::size_t>(firstVertex);
  const float nearer = primitive.vertices[first].nearer;
  return primitive.vertices[first + 1].nearer == nearer && primitive.vertices[first + 2].nearer == nearer;
}

// A depth-tested triangle's 1/z as a plane over native VRAM coordinates: its value at the first vertex, its x and y
// slopes per native pixel and that vertex's position; then the view units its written depth lies back by, and how much
// nearer than its vertices its depth lies, which all three share when it is shaded against a shadow map.
struct DepthPlane {
  float inverse = 0.0f;
  float slopeX = 0.0f;
  float slopeY = 0.0f;
  float originX = 0.0f;
  float originY = 0.0f;
  float back = 0.0f;
  float nearer = 0.0f;
};

// Whether a projection put all three corners in front of the eye: the triangle is drawn whole wherever they lie, free
// of the console's 11-bit positions and its limit on a polygon's size.
bool projectedWhole(const DrawPrimitive &primitive, int firstVertex) {
  const auto first = primitive.vertices.begin() + firstVertex;
  return std::all_of(first, first + 3, [](const present::RecordVertex &vertex) {
    return vertex.projected();
  });
}

// Whether the triangle's three depths are known and differ: one facing the view head on has the console's texels.
bool slopes(const DrawPrimitive &primitive, int firstVertex) {
  const auto depth = [&](int v) {
    return primitive.vertices[static_cast<std::size_t>(firstVertex) + static_cast<std::size_t>(v)].depth;
  };
  return depth(0) > 0.0f && depth(1) > 0.0f && depth(2) > 0.0f && (depth(0) != depth(1) || depth(0) != depth(2));
}

// A triangle less high than this many target pixels takes its depths where it is drawn, its corners on whole pixels.
constexpr double kThinTriangle = 8.0;

// The triangle's 1/depth as a plane over native VRAM coordinates, from its first vertex: 1/z is linear on screen. A
// thin one's plane is so steep that the rounding of its corners (`scaled`, target pixels) would carry its depth far
// past its vertices', so it runs through the rounded corners. The depth it leaves lies back by the mark's bin and by
// what its draw site sorts it back.
DepthPlane depthPlane(const DrawPrimitive &primitive,
                      int firstVertex,
                      const present::DepthMark &mark,
                      const TriVertex scaled[3],
                      int scale) {
  double x[3];
  double y[3];
  double w[3];
  float back = 0.0f;
  for (int i = 0; i < 3; i++) {
    const present::RecordVertex &v =
        primitive.vertices[static_cast<std::size_t>(firstVertex) + static_cast<std::size_t>(i)];
    x[i] = v.x + static_cast<double>(v.subX);
    y[i] = v.y + static_cast<double>(v.subY);
    w[i] = 1.0 / static_cast<double>(v.depth);
    back = std::max(back, v.back);
  }
  const auto area = [&] {
    return (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
  };
  const auto side = [&](int from, int to) {
    const double dx = x[to] - x[from];
    const double dy = y[to] - y[from];
    return dx * dx + dy * dy;
  };
  const double longest = std::sqrt(std::max({side(0, 1), side(1, 2), side(2, 0)}));
  if (std::abs(area()) * scale < kThinTriangle * longest) {
    for (int i = 0; i < 3; i++) {
      x[i] = static_cast<double>(scaled[i].x) / scale;
      y[i] = static_cast<double>(scaled[i].y) / scale;
    }
  }
  const double det = area();
  double a = 0.0;
  double b = 0.0;
  // A triangle with no area on screen covers nothing its plane could order.
  if (std::abs(det) > 1e-9) {
    a = ((w[1] - w[0]) * (y[2] - y[0]) - (w[2] - w[0]) * (y[1] - y[0])) / det;
    b = ((x[1] - x[0]) * (w[2] - w[0]) - (x[2] - x[0]) * (w[1] - w[0])) / det;
  }
  return {.inverse = static_cast<float>(w[0]),
          .slopeX = static_cast<float>(a),
          .slopeY = static_cast<float>(b),
          .originX = static_cast<float>(x[0]),
          .originY = static_cast<float>(y[0]),
          .back = mark.bin + back,
          .nearer = primitive.vertices[static_cast<std::size_t>(firstVertex)].nearer};
}

} // namespace

class RecordPlanner::Builder {
public:
  void begin(int scale,
             std::span<const std::uint16_t> clutPool,
             std::span<const std::uint16_t> uploadPool,
             std::span<const RecordCanvas> canvases,
             const std::optional<RecordReadBack> &readBack,
             bool declares,
             const RecordDepth &depth) {
    plan_.scale = scale;
    scale_ = scale;
    pass_ = Pass::Main;
    cropUi_ = false;
    depthTest_ = depth.test;
    perspective_ = depth.perspective;
    smooth_ = depth.smooth;
    plan_.patches.clear();
    plan_.patchScissors.clear();
    shadows_ = depth.shadows;
    covers_ = depth.covers;
    plan_.covers.clear();
    coverView_.reset();
    coverTemplates_ = 0;
    plan_.shadow.reset();
    plan_.surface.reset();
    plan_.sky.reset();
    plan_.skyBins = {};
    surface_.reset();
    flame_.reset();
    lava_.reset();
    sky_.reset();
    skyPolygons_ = 0;
    plan_.capture.reset();
    plan_.sampledCanvas = 0;
    readBack_ = readBack;
    canvasReads_ = !readBack;
    declared_.reset();
    declares_ = declares;
    sampling_.reset();
    plan_.ops.clear();
    plan_.depthRuns.clear();
    for (std::vector<RecordShape> &shapes : plan_.shapes) {
      shapes.clear();
    }
    plan_.batches.clear();
    for (std::vector<RecordRect> &rects : plan_.overwritten) {
      rects.clear();
    }
    for (std::vector<std::uint32_t> &syncs : plan_.syncs) {
      syncs.clear();
    }
    placed_.clear();
    for (std::size_t plane = 0; plane < kRecordPlanes; plane++) {
      grouped_.at(plane).setScale(scale, placed_);
      unseen_.at(plane).setScale(scale, placed_);
      deferredShapes_.at(plane).setScale(scale, placed_);
    }
    committed_ = {};
    for (WrittenMap &plane : read_) {
      plane.clear();
    }
    plan_.clutPool = clutPool;
    blendClut_ = present::kNoClut;
    plan_.uploadPool = uploadPool;
    canvases_ = canvases;
    crops_ = std::ranges::any_of(canvases, [](const RecordCanvas &canvas) {
      return canvas.crop();
    });
    batchStart_ = {};
    for (RectRegion &reads : batchReads_) {
      reads.clear();
    }
    for (RectRegion &writes : batchWrites_) {
      writes.clear();
    }
    lines_ = 0;
    depthGroups_ = 0;
    models_.clear();
    target(0);
  }

  void addPrimitive(const DrawPrimitive &primitive);
  void addFill(const present::VramFill &fill);
  void addCopy(const present::VramCopy &copy);
  void addUpload(const present::VramUpload &upload);
  // Each crop canvas's band copied from the image.
  void addCropSeed();
  void addReadBack(const present::ReadBackTexture &texture);
  void addRecolour(const present::Recolour &recolour);
  // The next `shade.polygons` polygons draw as Sky ops.
  void addSky(const present::SkyShade &shade) {
    sky_ = shade;
    skyPolygons_ = shade.polygons;
    if (plan_.sky) {
      SkyPuffReach::mark(shade, *plan_.sky, plan_.skyBins);
    }
  }
  // The depth-tested triangles after this shade against the scene `scene` names, when it is still kept.
  void addShadowScene(const present::ShadowSceneRef &scene) {
    if (depthTest_ == nullptr || shadows_ == nullptr) {
      return;
    }
    plan_.shadow = shadows_->find(scene.id);
    plan_.shadowView = scene.view;
  }

  // The record's Sky ops shade `scene`'s clouds.
  void addSkyScene(const present::SkyScene &scene) {
    plan_.sky = scene;
    if (sky_) {
      SkyPuffReach::mark(*sky_, scene, plan_.skyBins);
    }
  }

  // The surface polygons after this shade under `scene`.
  void addSurfaceScene(const present::SurfaceScene &scene) {
    plan_.surface = scene;
  }
  // The next polygon is the surface `polygon`, when a scene is in force and it is textured.
  void addSurfacePolygon(const present::SurfacePolygon &polygon) {
    surface_ = polygon;
  }
  // The next polygon bounds the fire `flame`, drawn as a Flame op.
  void addFlameShade(const present::FlameShade &flame) {
    flame_ = flame;
  }
  // The next polygon is the lava `lava`, drawn as a Lava op when it is a triangle whose corners have a depth.
  void addLavaShade(const present::LavaShade &lava) {
    lava_ = lava;
  }

  // The next `scene.templates` polygons are the draw state of the cover view it names, drawn at the last of them.
  void addCoverScene(const present::CoverScene &scene);

  // `sequence` is the planned record's, 0 for a VRAM upload.
  const RecordRasterPlan &finish(std::uint64_t sequence) {
    commitDeferred();
    closeBatch();
    plan_.readBack = declared_ ? declared_ : readBack_;
    if (plan_.sky && sky_) {
      skyLobes_.append(*plan_.sky, plan_.ops);
    }
    std::size_t shapes = 0;
    for (const std::vector<RecordShape> &plane : plan_.shapes) {
      shapes += plane.size();
    }
    PlacedTriangles::Counts grouped;
    PlacedTriangles::Counts unseen;
    for (std::size_t plane = 0; plane < kRecordPlanes; plane++) {
      const PlacedTriangles::Counts g = grouped_.at(plane).takeCounts();
      const PlacedTriangles::Counts u = unseen_.at(plane).takeCounts();
      grouped.queries += g.queries;
      grouped.candidates += g.candidates;
      unseen.queries += u.queries;
      unseen.candidates += u.candidates;
    }
    lucent::debug("record_plan",
                  "record {} scale {}: {} ops, {} shapes, {} batches, {} depth groups, {} lines; group grid {} queries "
                  "{} candidates, unseen grid {} queries {} candidates",
                  sequence,
                  plan_.scale,
                  plan_.ops.size(),
                  shapes,
                  plan_.batches.size(),
                  depthGroups_,
                  lines_,
                  grouped.queries,
                  grouped.candidates,
                  unseen.queries,
                  unseen.candidates);
    return plan_;
  }

private:
  // A shape of the op being planned, built in place at the end of its plane's plan_.shapes and kept there once the op
  // commits.
  struct OpShape {
    int plane = 0;
    std::uint32_t index = 0;
    bool whole = false;  // its corners lie on whole target pixels (PlacedStore::place)
    bool placed = false; // `triangles` holds its placement, once commit or secondFollowsFirst needs it
    PlacedStore::Range triangles;
  };
  struct PlaneRect {
    int plane = 0;
    RecordRect rect; // native pixels of the plane
  };

  // Where a triangle's parts start in opShapes_, opWrites_ and opReads_.
  struct OpParts {
    std::size_t shapes = 0;
    std::size_t writes = 0;
    std::size_t reads = 0;
  };
  // Ops with their parts out of plan_.shapes and opShapes_, in order; each op's parts end where it says.
  struct HeldOps {
    struct Entry {
      RecordOp op;
      bool readsDestination = false;
      std::uint32_t modelRun = 0;
      std::size_t shapesEnd = 0;
      std::size_t writesEnd = 0;
      std::size_t readsEnd = 0;
    };
    std::vector<Entry> ops;
    std::vector<OpShape> shapes;
    std::vector<RecordShape> drawn; // what each of `shapes` draws
    std::vector<PlaneRect> writes;
    std::vector<RecordRect> reads;

    void clear() {
      ops.clear();
      shapes.clear();
      drawn.clear();
      writes.clear();
      reads.clear();
    }
  };
  // What a polygon's triangles share: their op before depth, its depth mark and the planes' clips.
  struct PolygonSetup {
    RecordOp op;
    std::optional<present::DepthMark> mark;
    PlaneClips clips;
  };
  void addPolygon(const DrawPrimitive &primitive);
  // A triangle of `polygon` planned into opShapes_, opWrites_ and opReads_, uncommitted: its op's flags (the rest of
  // its op is polygon.op's), or nothing when it reaches no plane. `scaled` at the plan scale draws; `native`, the same
  // vertices at 1x, decides what the op writes.
  std::optional<std::uint32_t> addTriangle(const TriVertex scaled[3],
                                           const TriVertex native[3],
                                           const DrawPrimitive &primitive,
                                           const PolygonSetup &polygon,
                                           int firstVertex,
                                           bool offU,
                                           bool offV);
  // Whether a quad's second triangle, planned from op part `second` on, must commit after its first: it reads what the
  // first writes, or their shapes may share a sample where a depth group or an unordered blend tells them apart.
  bool secondFollowsFirst(const RecordOp &op, bool readsDestination, const OpParts &second);
  // Places the shapes in opShapes_ not yet placed.
  void placeOps();
  // A new shape of the op being planned on the current target plane, its fields to be filled.
  RecordShape &addOpShape(bool whole);
  // The planned op's shapes dropped from plan_.shapes and opShapes_.
  void dropOpShapes();
  // Commits the op parts from `second` on as their own op `secondOp`, after the parts before them as `firstOp`.
  void commitApart(const RecordOp &firstOp,
                   const RecordOp &secondOp,
                   bool readsDestination,
                   std::uint32_t modelRun,
                   const OpParts &second);
  void addSprite(const DrawPrimitive &primitive);
  // The cover view drawn as `primitive`, its template, says: one shape on each plane its draw area reaches.
  void addCover(const DrawPrimitive &primitive);
  // `run`'s shape on each plane its bound reaches under the current pass, uncommitted.
  void placeCover(const RecordDrawState &state, const std::shared_ptr<const present::CoverView> &view);
  void addLine(const DrawPrimitive &primitive);
  // A flat rectangle spanning the buffer's columns fills the margins; a read-back one continues past either edge.
  void addCanvasMargins(const DrawPrimitive &primitive);
  // A transfer's rects across a margin canvas's buffer columns reach its margins on those rows.
  void emitSpanningMargins(const WrappedRects &rects);
  // How `primitive` samples readBack_, or else a displayed buffer's canvas, when it does (RecordReadBack).
  std::optional<ReadBackShift> readBackShift(const DrawPrimitive &primitive) const;

  PlaneClips planeClips(const RecordDrawState &state) const;
  bool pushEdgeClips(const RecordDrawState &state, PlaneClips &clips) const;
  // A primitive's: a margins-only one (DrawPrimitive::marginsOnly) keeps only the margin canvases' margins.
  PlaneClips planeClips(const DrawPrimitive &primitive) const;
  void target(int plane);
  RecordOp primitiveOp(const DrawPrimitive &primitive, RecordOpKind kind);
  // Whether a texel of a semi-transparent primitive can blend: bit 15 of the texel says so (psx-spx GPU
  // "Semi-Transparency"), and a paletted texture's texels are its CLUT's entries.
  bool paletteBlends(const DrawPrimitive &primitive);
  // A Sky op of sky_ for `primitive`: every row, opaque, its centre moved by the draw offset.
  RecordOp skyOp(const DrawPrimitive &primitive) const;
  // A Flame op of flame_ for `primitive`, added onto its target.
  RecordOp flameOp(const DrawPrimitive &primitive) const;
  // Whether `primitive` can be drawn as lava_, and its Lava op.
  [[nodiscard]] bool lavaDraws(const DrawPrimitive &primitive) const;
  RecordOp lavaOp(const DrawPrimitive &primitive) const;
  void textureReads(const RecordDrawState &state, const TexelRange &u, const TexelRange &v);
  // A rect in VRAM-space scaled pixels placed on the current target plane, its pixels marked written separately.
  void place(const RecordShape &quad);
  // A triangle through `corners` (VRAM-space scaled pixels, moved by `shiftX`/`shiftY` from where its interpolants
  // lie) placed on the current target plane; returns its bounds there.
  // A depth-tested one carries its plane `depth`'s 1/z at each corner and its moved-back depth, and under perspective_
  // texels and colours perspective-correct across `triangle`, the unclipped triangle `corners` cut from. `whole`:
  // `corners` lie on whole target pixels.
  RecordRect placeTriangle(const ClipPoint *corners,
                           const ClipPoint *triangle,
                           const ChannelSetup *channels,
                           double shiftX,
                           double shiftY,
                           std::uint32_t texels,
                           const DepthPlane *depth,
                           bool whole);
  // The triangle through `scaled` drawn as `patch` on the current target plane, which `clip` scissors: its interpolants
  // and depth as placeTriangle's uncut, and its bounds there; nothing when the patch is flat at this scale.
  std::optional<RecordRect> placePatch(const TriVertex scaled[3],
                                       const ChannelSetup *channels,
                                       std::uint32_t texels,
                                       const DepthPlane *depth,
                                       const SmoothPatch &patch,
                                       const Clip &clip);
  // `rect`, VRAM-space native pixels, in the current target plane's written-map pixels.
  PlaneRect planeRect(const RecordRect &rect) const;
  // VRAM-space native pixels the op writes on the current target plane.
  void markWritten(const RecordRect &rect);
  // A VRAM-space native rect drawn and written on the current target plane.
  void emit(const RecordRect &rect, std::uint32_t param = 0);
  // A VRAM-space scaled quad drawn on the current target plane, `written` its native footprint.
  void emit(const RecordRect &written, const RecordShape &quad);
  // VRAM rects written by a transfer, into VRAM and where they land in each canvas buffer.
  void emitTransferRects(const WrappedRects &rects);
  // A copy placed past its whole pixels, as emitTransferRects for one rect: `quad` scaled, `written` its footprint.
  void emitPlacedTransfer(const RecordRect &written, const RecordShape &quad);
  // Keeps the op when its native footprint reached a plane, whatever its shapes at this scale. A depth-tested op draws
  // in `modelRun`, a Model part's stencil id, unless it is a Polygon, which draws in its depth group.
  // A blend that would need a sync or a batch of its own is deferred instead, until a later op covers, samples or
  // writes what it draws or samples: ops that share no pixel draw the same in either order, so the many shiny faces of
  // a model, each drawn over its own opaque one, wait for one sync together.
  void commit(const RecordOp &op, bool readsDestination, std::uint32_t modelRun = 0);
  // `commit` for a planned op that reaches a plane, at its turn.
  void commitNow(const RecordOp &op, bool readsDestination, std::uint32_t modelRun);
  // Whether the planned op may wait in deferred_.
  [[nodiscard]] bool defers(const RecordOp &op) const;
  // Whether the planned op has to come after every op of deferred_.
  bool followsDeferred(const RecordOp &op, bool readsDestination);
  // Whether the planned op samples what the open batch wrote.
  bool samplesBatch();
  // The ops of deferred_ committed, before the planned one if any.
  void commitDeferred();
  // The planned op's parts moved to the end of `held`, and entry `index` of `held` made the planned op.
  void hold(HeldOps &held, const RecordOp &op, bool readsDestination, std::uint32_t modelRun);
  void resume(const HeldOps &held, std::size_t index);
  // Marks what the op reads in read_ and, for an opaque fill, adds what it writes unread to plan_.overwritten.
  void noteReads(const RecordOp &op, bool readsDestination);
  // The depth group number of a tested polygon placed as opShapes_: a new group when one of its triangles may share a
  // sample with the open group's.
  std::uint32_t depthGroup();
  void closeDepthGroup();
  // The stencil id of `model` in this record.
  std::uint32_t modelId(std::uint32_t model);
  void closeBatch();

  // A primitive reaching a crop canvas is planned twice: first at its layer's scale onto the crop canvases alone, then
  // at the plan scale onto the image and any margin canvas. The crop op comes first so it reads what the plan op does.
  enum class Pass : std::uint8_t { Main, Crop };
  // Whether `plane` is a crop canvas.
  bool cropPlane(int plane) const {
    return plane != 0 && canvases_[static_cast<std::size_t>(plane - 1)].crop();
  }
  // A margin canvas continues the picture past VRAM's columns; the image and a crop canvas wrap as VRAM does.
  bool unwraps(int plane) const {
    return plane != 0 && !cropPlane(plane);
  }
  // The planned primitive drawn in its kind's way (polygon, sprite or line).
  void addShape(const DrawPrimitive &primitive);
  // VRAM rects a transfer writes into a crop canvas: `ui` maps them as the UI layer, else as the world.
  void emitCropTransferRects(const WrappedRects &rects, bool ui);

  RecordRasterPlan plan_;
  std::span<const RecordCanvas> canvases_;
  bool crops_ = false;
  Pass pass_ = Pass::Main;
  bool cropUi_ = false; // the crop pass draws the UI layer
  int scale_ = 1;       // the scale the op being planned is set up at
  int plane_ = 0;
  int originX_ = 0; // native, VRAM-space position of the target plane's pixel (0, 0)
  int originY_ = 0;
  int scaledOriginX_ = 0; // the same at scale_, in its target pixels
  int scaledOriginY_ = 0;
  std::uint32_t mapping_ = kMappingPlane;
  std::array<WrittenMap, kRecordPlanes> written_;
  PlacedStore placed_;                                 // the plan's placed shapes, for both sets below
  std::array<PlacedTriangles, kRecordPlanes> grouped_; // the open depth group's triangles
  // Triangles drawn since a blending read last saw the plane: since the batch began, or since a sync in-pass.
  std::array<PlacedTriangles, kRecordPlanes> unseen_;
  HeldOps deferred_;                                          // blends waiting for their turn (commit)
  HeldOps turn_;                                              // those commitDeferred is committing
  HeldOps planned_;                                           // the planned op meanwhile
  std::array<PlacedTriangles, kRecordPlanes> deferredShapes_; // what deferred_ draws
  WrittenMap deferredWrites_;                                 // what it writes of the image
  WrittenMap deferredReads_;                                  // what it samples of it
  std::array<WrittenMap, kRecordPlanes> read_;        // pixels the record read so far (RecordRasterPlan::overwritten)
  std::array<RectRegion, kRecordPlanes> batchReads_;  // RecordPlaneBatch::reads of the open batch
  std::array<RectRegion, kRecordPlanes> batchWrites_; // RecordPlaneBatch::dirty of the open batch
  bool groupOpen_ = false;
  int depthGroups_ = 0;
  std::vector<std::uint32_t> models_; // the record's Model models, by first appearance
  std::array<std::uint32_t, kRecordPlanes> batchStart_{};
  std::array<std::uint32_t, kRecordPlanes> committed_{}; // plan_.shapes committed per plane; the planned op's follow
  std::vector<OpShape> opShapes_;
  std::uint32_t modelRun_ = 0; // the polygon being planned's Model stencil id, once a triangle of it is framed
  // A quad's second triangle's parts, held while its first commits alone.
  std::vector<OpShape> heldShapes_;
  std::vector<RecordShape> heldDrawn_;
  std::vector<PlaneRect> heldWrites_;
  std::vector<RecordRect> heldReads_;
  std::vector<PlaneRect> opWrites_;
  std::vector<RecordRect> opReads_;
  std::vector<PlaneRect> opPlaneReads_; // the planned primitive's canvas reads, for each op it commits
  bool reaches_ = false;
  int lines_ = 0;                              // line primitives planned
  std::uint32_t blendClut_ = present::kNoClut; // paletteBlends' last CLUT, and its answer
  bool blendClutBlends_ = true;

public:
  bool destinationInPass = false; // RecordPlanner::setDestinationReadsInPass
  bool destinationOrdered = false;
  std::uint32_t letteredFonts = 0;                            // RecordPlanner::setLetteredFonts
  const present::TextureReplacements *replacements = nullptr; // RecordPlanner::setReplacements
  float moment = 1.0f;                                        // the planned record's (FrameRecord::moment)
  std::size_t entry = 0;                                      // the planned entry's index in its record
  // The record's patches, before its entries are planned.
  void smooth(std::span<const present::RecordEntry> entries) {
    smoothing_.build(entries, smooth_);
  }

private:
  std::optional<RecordReadBack> readBack_; // what primitives sample
  std::optional<RecordReadBack> declared_; // this record's declaration, from the next record on
  bool declares_ = false;
  const present::DepthTest *depthTest_ = nullptr; // null: every primitive in slot order
  const present::ShadowScenes *shadows_ = nullptr;
  bool perspective_ = false; // triangles with a depth: texels and colours perspective-correct
  RecordSmooth smooth_;
  RecordSmoothing smoothing_;
  std::optional<present::SkyShade> sky_; // the shade the next skyPolygons_ polygons take
  std::uint32_t skyPolygons_ = 0;
  SkyPuffLobes skyLobes_;
  std::optional<present::SurfacePolygon> surface_; // the next polygon's
  std::optional<present::FlameShade> flame_;       // the next polygon's
  std::optional<present::LavaShade> lava_;         // the next polygon's
  const present::CoverViews *covers_ = nullptr;
  // The cover view the record's CoverScene names, until its last template polygon, and how many are still to come.
  std::shared_ptr<const present::CoverView> coverView_;
  std::uint32_t coverTemplates_ = 0;
  std::optional<ReadBackShift> sampling_; // the primitive being planned's
  bool canvasReads_ = false;              // no capture held or taken yet in this record
};

// The clips of a draw area standing at its buffer's drawn edge (RecordDrawState::areaEdge): the part still inside the
// buffer, and the part in each margin. False when no margin canvas holds the area, or it is as wide as its buffer: an
// element that puts the whole picture's area back.
bool RecordPlanner::Builder::pushEdgeClips(const RecordDrawState &state, PlaneClips &clips) const {
  const Clip area = nativeClip(state);
  for (std::size_t i = 0; i < canvases_.size(); i++) {
    const RecordCanvas &canvas = canvases_[i];
    const RecordRect &buffer = canvas.buffer;
    if (canvas.crop() || area.x0 < buffer.x0 || area.x1 >= buffer.x1 || area.y0 >= buffer.y1 || area.y1 < buffer.y0) {
      continue;
    }
    if (area.x0 == buffer.x0 && area.x1 == buffer.x1 - 1) {
      return false;
    }
    const int dx = state.areaEdge < 0 ? -canvas.left : canvas.right;
    const int y0 = std::max(area.y0, buffer.y0);
    const int y1 = std::min(area.y1, buffer.y1 - 1);
    const auto push = [&](int plane, int x0, int x1) {
      const Clip clip{std::max(area.x0 + dx, x0), y0, std::min(area.x1 + dx, x1), y1};
      if (clip.x0 <= clip.x1 && clip.y0 <= clip.y1) {
        clips.push_back(PlaneClip{plane, clip});
      }
    };
    push(0, buffer.x0, buffer.x1 - 1);
    push(1 + static_cast<int>(i), buffer.x0 - canvas.left, buffer.x0 - 1);
    push(1 + static_cast<int>(i), buffer.x1, buffer.x1 - 1 + canvas.right);
    return true;
  }
  return false;
}

PlaneClips RecordPlanner::Builder::planeClips(const RecordDrawState &state) const {
  const Clip area = nativeClip(state);
  PlaneClips clips;
  if (pass_ == Pass::Crop) {
    for (std::size_t i = 0; i < canvases_.size(); i++) {
      const RecordCanvas &canvas = canvases_[i];
      if (!canvas.crop()) {
        continue;
      }
      const RecordRect &shown = cropUi_ ? canvas.uiBuffer : canvas.buffer;
      const Clip clip{std::max(area.x0, shown.x0),
                      std::max(area.y0, shown.y0),
                      std::min(area.x1, shown.x1 - 1),
                      std::min(area.y1, shown.y1 - 1)};
      if (clip.x0 <= clip.x1 && clip.y0 <= clip.y1) {
        clips.push_back(PlaneClip{1 + static_cast<int>(i), clip});
      }
    }
    return clips;
  }
  if (state.areaEdge != 0 && pushEdgeClips(state, clips)) {
    return clips;
  }
  clips.push_back({0, area});
  // A margin canvas draws only its margins: its buffer's columns are the image's, copied in after the record
  // (RecordRasterizer::copyInteriors), so each pixel is shaded once.
  for (std::size_t i = 0; i < canvases_.size(); i++) {
    const RecordCanvas &canvas = canvases_[i];
    if (canvas.crop() || !drawAreaSpansBuffer(state, canvas.buffer)) {
      continue;
    }
    const RecordRect &buffer = canvas.buffer;
    const int y0 = std::max(area.y0, buffer.y0);
    const int y1 = std::min(area.y1, buffer.y1 - 1);
    const Clip margins[] = {{buffer.x0 - canvas.left, y0, buffer.x0 - 1, y1},
                            {buffer.x1, y0, buffer.x1 - 1 + canvas.right, y1}};
    for (const Clip &clip : margins) {
      if (clip.x0 <= clip.x1 && clip.y0 <= clip.y1) {
        clips.push_back(PlaneClip{1 + static_cast<int>(i), clip});
      }
    }
  }
  return clips;
}

PlaneClips RecordPlanner::Builder::planeClips(const DrawPrimitive &primitive) const {
  const PlaneClips clips = planeClips(primitive.state);
  if (!primitive.marginsOnly) {
    return clips;
  }
  PlaneClips margins;
  for (const PlaneClip &clip : clips) {
    if (unwraps(clip.plane)) {
      margins.push_back(clip);
    }
  }
  return margins;
}

void RecordPlanner::Builder::target(int plane) {
  plane_ = plane;
  originX_ = plane == 0 ? 0 : canvases_[static_cast<std::size_t>(plane - 1)].originX();
  originY_ = plane == 0 ? 0 : canvases_[static_cast<std::size_t>(plane - 1)].originY();
  scaledOriginX_ = originX_ * scale_;
  scaledOriginY_ = originY_ * scale_;
  mapping_ = kMappingPlane;
  if (cropPlane(plane)) {
    const RecordCanvas &canvas = canvases_[static_cast<std::size_t>(plane - 1)];
    mapping_ = cropUi_ ? kMappingCropUi : kMappingCropWorld;
    if (cropUi_) {
      scaledOriginX_ = canvas.uiOriginX;
      scaledOriginY_ = canvas.uiOriginY;
    }
  }
}

RecordOp RecordPlanner::Builder::skyOp(const DrawPrimitive &primitive) const {
  RecordOp op = SkyShadeWords::op(*sky_);
  op[kOpFlags] = static_cast<std::uint32_t>(RecordOpKind::Sky) | (primitive.state.maskSet ? kOpMaskSet : 0u);
  op[kSkyCentreX] = std::bit_cast<std::uint32_t>(sky_->centreX + static_cast<float>(primitive.state.offsetX));
  op[kSkyCentreY] = std::bit_cast<std::uint32_t>(sky_->centreY + static_cast<float>(primitive.state.offsetY));
  return op;
}

RecordOp RecordPlanner::Builder::flameOp(const DrawPrimitive &primitive) const {
  const present::FlameShade &flame = *flame_;
  RecordOp op{};
  op[kOpFlags] = static_cast<std::uint32_t>(RecordOpKind::Flame) | kOpSemi |
                 (primitive.state.maskCheck ? kOpMaskCheck : 0u) | (primitive.state.maskSet ? kOpMaskSet : 0u);
  op[kFlameBase] = std::bit_cast<std::uint32_t>(flame.base[0]);
  op[kFlameBase + 1] = std::bit_cast<std::uint32_t>(flame.base[1]);
  op[kFlameUp] = std::bit_cast<std::uint32_t>(flame.up[0]);
  op[kFlameUp + 1] = std::bit_cast<std::uint32_t>(flame.up[1]);
  op[kFlameHalfWidth] = std::bit_cast<std::uint32_t>(flame.halfWidth);
  op[kFlameTime] = std::bit_cast<std::uint32_t>(flame.time);
  op[kFlameSeed] = flame.seed;
  op[kFlameLife] = std::bit_cast<std::uint32_t>(flame.life);
  for (std::size_t i = 0; i < flame.ramp.size(); i++) {
    op[kFlameRamp + i] = flame.ramp.at(i);
  }
  op[kFlameForm] = static_cast<std::uint32_t>(flame.shape) | (flame.sparks << 8);
  return op;
}

namespace {

// Where corner `i` lies, native pixels.
std::array<double, 2> cornerAt(const DrawPrimitive &primitive, std::size_t i) {
  const present::RecordVertex &corner = primitive.vertices.at(i);
  return {static_cast<double>(corner.x) + static_cast<double>(corner.subX),
          static_cast<double>(corner.y) + static_cast<double>(corner.subY)};
}

// Twice the signed area of the first triangle, native pixels.
double twiceArea(const DrawPrimitive &primitive) {
  const auto [x0, y0] = cornerAt(primitive, 0);
  const auto [x1, y1] = cornerAt(primitive, 1);
  const auto [x2, y2] = cornerAt(primitive, 2);
  return ((x1 - x0) * (y2 - y0)) - ((x2 - x0) * (y1 - y0));
}

} // namespace

bool RecordPlanner::Builder::lavaDraws(const DrawPrimitive &primitive) const {
  constexpr double kLeastArea = 1.0e-6; // thinner covers no pixel's centre
  return lava_ && primitive.vertexCount == 3 && std::abs(twiceArea(primitive)) > kLeastArea &&
         std::all_of(primitive.vertices.begin(), primitive.vertices.begin() + 3, [](const present::RecordVertex &v) {
           return v.depth > 0.0f;
         });
}

RecordOp RecordPlanner::Builder::lavaOp(const DrawPrimitive &primitive) const {
  const present::LavaShade &lava = *lava_;
  RecordOp op{};
  op[kOpFlags] = static_cast<std::uint32_t>(RecordOpKind::Lava) | (primitive.state.maskCheck ? kOpMaskCheck : 0u) |
                 (primitive.state.maskSet ? kOpMaskSet : 0u);
  const std::array<double, 2> p0 = cornerAt(primitive, 0);
  const std::array<double, 2> p1 = cornerAt(primitive, 1);
  const std::array<double, 2> p2 = cornerAt(primitive, 2);
  const double area = twiceArea(primitive);
  // What is linear on the triangle is, over depth, linear on screen.
  const auto plane = [&](std::size_t field, const auto &valueAt) {
    std::array<double, 3> over{};
    for (std::size_t i = 0; i < over.size(); ++i) {
      over.at(i) =
          static_cast<double>(valueAt(lava.corners.at(i))) / static_cast<double>(primitive.vertices.at(i).depth);
    }
    const double b = (((over[1] - over[0]) * (p2[1] - p0[1])) - ((over[2] - over[0]) * (p1[1] - p0[1]))) / area;
    const double c = (((over[2] - over[0]) * (p1[0] - p0[0])) - ((over[1] - over[0]) * (p2[0] - p0[0]))) / area;
    op.at(field) = std::bit_cast<std::uint32_t>(static_cast<float>(over[0] - (b * p0[0]) - (c * p0[1])));
    op.at(field + 1) = std::bit_cast<std::uint32_t>(static_cast<float>(b));
    op.at(field + 2) = std::bit_cast<std::uint32_t>(static_cast<float>(c));
  };
  plane(kLavaX, [](const present::LavaShade::Corner &corner) {
    return corner.x;
  });
  plane(kLavaZ, [](const present::LavaShade::Corner &corner) {
    return corner.z;
  });
  plane(kLavaLight, [](const present::LavaShade::Corner &corner) {
    return corner.light;
  });
  plane(kLavaNearness, [](const present::LavaShade::Corner &) {
    return 1.0f;
  });
  op[kLavaTick] = lava.tick;
  op[kLavaShare] = std::bit_cast<std::uint32_t>(lava.share);
  for (std::size_t i = 0; i < lava.ramp.size(); i++) {
    op[kLavaRamp + i] = lava.ramp.at(i);
  }
  return op;
}

bool RecordPlanner::Builder::paletteBlends(const DrawPrimitive &primitive) {
  if (!primitive.textured || primitive.clutOffset == present::kNoClut || primitive.state.texMode > 1) {
    return true;
  }
  if (primitive.clutOffset != blendClut_) {
    const std::size_t count = primitive.state.texMode == 0 ? 16u : 256u;
    if (primitive.clutOffset + count > plan_.clutPool.size()) {
      return true;
    }
    blendClut_ = primitive.clutOffset;
    std::uint16_t bits = 0;
    for (const std::uint16_t entry : plan_.clutPool.subspan(primitive.clutOffset, count)) {
      bits |= entry;
    }
    blendClutBlends_ = (bits & 0x8000u) != 0u;
  }
  return blendClutBlends_;
}

RecordOp RecordPlanner::Builder::primitiveOp(const DrawPrimitive &primitive, RecordOpKind kind) {
  const RecordDrawState &state = primitive.state;
  RecordOp op{};
  std::uint32_t flags = static_cast<std::uint32_t>(kind);
  flags |= primitive.textured ? kOpTextured : 0u;
  flags |= primitive.modulate ? kOpModulate : 0u;
  flags |= primitive.gouraud ? kOpGouraud : 0u;
  flags |= primitive.semiTransparent ? kOpSemi : 0u;
  flags |= state.maskCheck ? kOpMaskCheck : 0u;
  flags |= state.maskSet ? kOpMaskSet : 0u;
  flags |= static_cast<std::uint32_t>(state.blendMode & 3) << kOpBlendShift;
  flags |= static_cast<std::uint32_t>(state.texMode & 3) << kOpTexModeShift;
  flags |= primitive.flipX ? kOpFlipX : 0u;
  flags |= primitive.flipY ? kOpFlipY : 0u;
  // At native scale a font's own bitmap is exact; lettering's is not its text.
  if (primitive.outlineFont && (scale_ > 1 || ((letteredFonts >> *primitive.outlineFont) & 1u) != 0u)) {
    flags |= kOpOutline;
  }
  op[kOpFlags] = flags;
  const present::RecordVertex &v0 = primitive.vertices[0];
  op[kOpColour] = static_cast<std::uint32_t>(v0.r) | (static_cast<std::uint32_t>(v0.g) << 8) |
                  (static_cast<std::uint32_t>(v0.b) << 16);
  if ((flags & kOpOutline) != 0u) {
    op[kOpColour] |= static_cast<std::uint32_t>(*primitive.outlineFont) << kOpColourFontShift;
  }
  if (replacements != nullptr && (flags & kOpOutline) == 0u && !sampling_) {
    if (const std::optional<present::TextureReplacements::Stamp> stamp =
            replacements->find(primitive, plan_.clutPool, moment)) {
      op[kOpFlags] |= kOpReplace;
      op[kOpReplaceTexel] = halves(stamp->texelX, stamp->texelY);
      op[kOpReplaceAtlas] = halves(stamp->atlasX, stamp->atlasY);
      op[kOpReplaceSize] = halves(stamp->width, stamp->height);
      op[kOpReplaceScale] = static_cast<std::uint32_t>(stamp->scale) |
                            (stamp->indexed ? static_cast<std::uint32_t>(kOpReplaceIndexed) : 0u) |
                            (stamp->semiTransparent ? static_cast<std::uint32_t>(kOpReplaceSemiTransparent) : 0u) |
                            (stamp->fromPack ? static_cast<std::uint32_t>(kOpReplacePack) : 0u);
    }
  }
  // A palette with no blending entry draws opaque, so it need not read what it covers. Replacement art, a glyph's
  // edge, a read-back texel and a surface decide their own.
  if ((op[kOpFlags] & (kOpSemi | kOpReplace | kOpOutline)) == kOpSemi && !sampling_ && !surface_ &&
      !paletteBlends(primitive)) {
    op[kOpFlags] &= ~static_cast<std::uint32_t>(kOpSemi);
  }
  // psx-spx GP0(E2h): texcoord = (texcoord AND NOT(mask * 8)) OR ((offset AND mask) * 8). The two parts share no bit,
  // so the OR is an add, which also carries the texture page's first texel.
  const auto tww = static_cast<std::uint32_t>(state.windowMaskX);
  const auto twh = static_cast<std::uint32_t>(state.windowMaskY);
  const auto twx = static_cast<std::uint32_t>(state.windowOffsetX);
  const auto twy = static_cast<std::uint32_t>(state.windowOffsetY);
  op[kOpWindowXAnd] = ~(tww << 3);
  op[kOpWindowXAdd] = ((twx & tww) << 3) + (static_cast<std::uint32_t>(state.texPageX) << (2 - state.texMode));
  op[kOpWindowYAnd] = ~(twh << 3);
  op[kOpWindowYAdd] = ((twy & twh) << 3) + static_cast<std::uint32_t>(state.texPageY);
  op[kOpClut] = primitive.clutOffset == present::kNoClut ? 0u : primitive.clutOffset;
  if (sampling_) {
    op[kOpFlags] |= kOpReadBack | (sampling_->plane != 0 ? kOpCanvasTexels : 0u);
    op[kOpReadBackX] = static_cast<std::uint32_t>(sampling_->x - sampling_->originX);
    op[kOpReadBackY] = static_cast<std::uint32_t>(sampling_->y - sampling_->originY);
    op[kOpReadBackWeights] = sampling_->weights;
    if (sampling_->plane != 0) {
      op[kOpCanvasOrigin] = halves(sampling_->originX, sampling_->originY);
      op[kOpCanvasColumns] =
          halves(sampling_->buffer.x0 - sampling_->originX, sampling_->buffer.x1 - sampling_->originX);
    }
  }
  return op;
}

std::optional<ReadBackShift> RecordPlanner::Builder::readBackShift(const DrawPrimitive &primitive) const {
  const RecordDrawState &state = primitive.state;
  // A held capture is the record's one read-back source (RecordRasterizer binds it in the canvas's place).
  const int texMode = readBack_ ? readBack_->texMode : 2;
  if (!primitive.textured || state.texMode != texMode || state.windowMaskX != 0 || state.windowMaskY != 0) {
    return std::nullopt;
  }
  // The pixels drawn, and one offset from each to the texel it shows.
  const present::RecordVertex &first = primitive.vertices[0];
  const int du = first.u - first.x;
  const int dv = first.v - first.y;
  RecordRect pixels{first.x, first.y, first.x, first.y};
  // A texel is a byte, so a page's edge at 256 is written 255.
  const auto onePerPixel = [this](int texel, int pixel, int offset) {
    return texel - pixel == offset || (readBack_ && texel == 255 && pixel + offset == 256);
  };
  if (primitive.kind == PrimitiveKind::Sprite) {
    if (primitive.flipX || primitive.flipY) {
      return std::nullopt;
    }
    pixels.x1 = first.x + primitive.width;
    pixels.y1 = first.y + primitive.height;
  } else if (primitive.kind == PrimitiveKind::Polygon) {
    for (int i = 0; i < primitive.vertexCount; i++) {
      const present::RecordVertex &vertex = primitive.vertices[static_cast<std::size_t>(i)];
      if (vertex.subX != 0.0f || vertex.subY != 0.0f || !onePerPixel(vertex.u, vertex.x, du) ||
          !onePerPixel(vertex.v, vertex.y, dv)) {
        return std::nullopt;
      }
      pixels = {std::min(pixels.x0, vertex.x),
                std::min(pixels.y0, vertex.y),
                std::max(pixels.x1, vertex.x),
                std::max(pixels.y1, vertex.y)};
    }
  } else {
    return std::nullopt;
  }
  // Covered pixels stop short of the right and bottom vertices; their texels must not wrap at 256.
  const int u0 = pixels.x0 + du;
  const int v0 = pixels.y0 + dv;
  const int u1 = pixels.x1 + du;
  const int v1 = pixels.y1 + dv;
  if (u0 < 0 || v0 < 0 || u1 > 256 || v1 > 256 || u1 <= u0 || v1 <= v0) {
    return std::nullopt;
  }
  const int uAdd = state.texPageX << (2 - state.texMode);
  const RecordRect texels{u0 + uAdd, v0 + state.texPageY, u1 + uAdd, v1 + state.texPageY};
  if (!readBack_) {
    if (!canvasReads_) {
      return std::nullopt;
    }
    // 15-bit texels are VRAM pixels: a displayed buffer's, read from its canvas.
    for (std::size_t i = 0; i < canvases_.size(); i++) {
      const RecordCanvas &canvas = canvases_[i];
      const int plane = 1 + static_cast<int>(i);
      if (canvas.crop() || !containsRect(canvas.buffer, texels) ||
          (plan_.sampledCanvas != 0 && plan_.sampledCanvas != plane)) {
        continue;
      }
      const RecordRect window = canvas.window();
      return ReadBackShift{
          .x = uAdd + du,
          .y = state.texPageY + dv,
          .captured = {canvas.originX() + window.x0, canvas.originY(), canvas.originX() + window.x1, canvas.buffer.y1},
          .plane = plane,
          .originX = canvas.originX(),
          .originY = canvas.originY(),
          .buffer = canvas.buffer,
          .sampled = {canvas.originX() + window.x0,
                      pixels.y0 + state.texPageY + dv,
                      canvas.originX() + window.x1,
                      std::min(pixels.y1 + state.texPageY + dv + 1, canvas.buffer.y1)}};
    }
    return std::nullopt;
  }
  const RecordReadBack &readBack = *readBack_;
  // A page's last row of tiles may reach past the draw area, and past what was read.
  const Clip area = nativeClip(state);
  const RecordRect drawn{std::max(pixels.x0, area.x0),
                         std::max(pixels.y0, area.y0),
                         std::min(pixels.x1, area.x1 + 1),
                         std::min(pixels.y1, area.y1 + 1)};
  const int toTexelX = uAdd + du;
  const int toTexelY = state.texPageY + dv;
  if (drawn.x1 <= drawn.x0 || drawn.y1 <= drawn.y0 ||
      !containsRect(readBack.page,
                    {drawn.x0 + toTexelX, drawn.y0 + toTexelY, drawn.x1 + toTexelX, drawn.y1 + toTexelY})) {
    return std::nullopt;
  }
  const ReadBackShift shift{.x = toTexelX - readBack.page.x0 + readBack.read.x0,
                            .y = toTexelY - readBack.page.y0 + readBack.read.y0,
                            .captured = readBack.captured,
                            .weights = readBack.weights,
                            .originX = readBack.captured.x0,
                            .originY = readBack.captured.y0};
  if (!containsRect(readBack.captured,
                    {drawn.x0 + shift.x, drawn.y0 + shift.y, drawn.x1 + shift.x, drawn.y1 + shift.y})) {
    return std::nullopt;
  }
  return shift;
}

void RecordPlanner::Builder::textureReads(const RecordDrawState &state, const TexelRange &u, const TexelRange &v) {
  if (u.empty() || v.empty()) {
    return;
  }
  const int uAnd = static_cast<int>(~(static_cast<unsigned>(state.windowMaskX) << 3) & 0xFFu);
  const int vAnd = static_cast<int>(~(static_cast<unsigned>(state.windowMaskY) << 3) & 0xFFu);
  const int uLow = state.windowMaskX != 0 ? 0 : u.low;
  const int uHigh = state.windowMaskX != 0 ? uAnd : u.high;
  const int vLow = state.windowMaskY != 0 ? 0 : v.low;
  const int vHigh = state.windowMaskY != 0 ? vAnd : v.high;
  const int shift = 2 - state.texMode;
  const int uAdd = ((state.windowOffsetX & state.windowMaskX) << 3) + (state.texPageX << shift);
  const int vAdd = ((state.windowOffsetY & state.windowMaskY) << 3) + state.texPageY;
  const int columnLow = (uLow + uAdd) >> shift;
  const int columnHigh = (uHigh + uAdd) >> shift;
  for (const RecordRect &rect : wrappedRects({columnLow, vLow + vAdd, columnHigh - columnLow + 1, vHigh - vLow + 1})) {
    opReads_.push_back(rect);
  }
}

RecordShape &RecordPlanner::Builder::addOpShape(bool whole) {
  std::vector<RecordShape> &shapes = plan_.shapes[static_cast<std::size_t>(plane_)];
  opShapes_.push_back(OpShape{.plane = plane_, .index = static_cast<std::uint32_t>(shapes.size()), .whole = whole});
  return shapes.emplace_back();
}

void RecordPlanner::Builder::dropOpShapes() {
  for (std::size_t plane = 0; plane < kRecordPlanes; plane++) {
    plan_.shapes[plane].resize(committed_[plane]);
  }
  opShapes_.clear();
}

void RecordPlanner::Builder::place(const RecordShape &quad) {
  RecordShape &shape = addOpShape(true);
  shape = quad;
  shape.x0 -= scaledOriginX_;
  shape.y0 -= scaledOriginY_;
  shape.x1 -= scaledOriginX_;
  shape.y1 -= scaledOriginY_;
  shape.mapping = mapping_;
}

RecordRect RecordPlanner::Builder::placeTriangle(const ClipPoint *corners,
                                                 const ClipPoint *triangle,
                                                 const ChannelSetup *channels,
                                                 double shiftX,
                                                 double shiftY,
                                                 std::uint32_t texels,
                                                 const DepthPlane *depth,
                                                 bool whole) {
  RecordShape &shape = addOpShape(whole);
  shape.mapping = mapping_;
  shape.kind = kShapeTriangle;
  shape.texels = texels;
  const DepthPlane field = depth != nullptr ? *depth : DepthPlane{};
  const double s = scale_;
  // The plane lies over the plotted native pixels, as the depth the guest's draw left there.
  const auto inverseDepth = [&](double x, double y) {
    return field.inverse + field.slopeX * (x / s - field.originX) + field.slopeY * (y / s - field.originY);
  };
  // Under perspective_, each corner's texel and colour are the triangle's vertices' weighted by their 1/z.
  std::array<double, 3> vertexDepth{};
  std::array<std::array<double, 2>, 3> vertexTexel{};
  const double area = (triangle[1].x - triangle[0].x) * (triangle[2].y - triangle[0].y) -
                      (triangle[2].x - triangle[0].x) * (triangle[1].y - triangle[0].y);
  bool perspective = perspective_ && depth != nullptr && std::abs(area) > 1e-9;
  for (std::size_t v = 0; perspective && v < 3; v++) {
    vertexDepth.at(v) = inverseDepth(triangle[v].x, triangle[v].y);
    vertexTexel.at(v) = {channels[3].plane(triangle[v].x - shiftX, triangle[v].y - shiftY),
                         channels[4].plane(triangle[v].x - shiftX, triangle[v].y - shiftY)};
    perspective = vertexDepth.at(v) > 0.0;
  }
  shape.perspective = perspective ? 1u : 0u;
  // Interpolants lie where the console's walk puts them, before an 11-bit wrap moved the plotted pixels.
  std::array<double, 3> ix{};
  std::array<double, 3> iy{};
  double x0 = corners[0].x;
  double y0 = corners[0].y;
  double x1 = x0;
  double y1 = y0;
  for (std::size_t k = 0; k < 3; k++) {
    const double x = corners[k].x;
    const double y = corners[k].y;
    x0 = std::min(x0, x);
    y0 = std::min(y0, y);
    x1 = std::max(x1, x);
    y1 = std::max(y1, y);
    ix.at(k) = x - shiftX;
    iy.at(k) = y - shiftY;
    shape.corners.at(k).x = static_cast<float>(x - scaledOriginX_);
    shape.corners.at(k).y = static_cast<float>(y - scaledOriginY_);
  }
  const RecordRect bounds{static_cast<int>(floorWhole(x0)),
                          static_cast<int>(floorWhole(y0)),
                          static_cast<int>(ceilWhole(x1)),
                          static_cast<int>(ceilWhole(y1))};
  if (!perspective) {
    // Every pixel's colour is the console's value there, wherever the corners lie.
    shape.colours = colourPlanes(
        channels, bounds.x0 - static_cast<std::int64_t>(shiftX), bounds.y0 - static_cast<std::int64_t>(shiftY));
    for (std::size_t k = 0; k < 3; k++) {
      shape.corners.at(k).u = static_cast<float>(channels[3].plane(ix[k], iy[k]));
      shape.corners.at(k).v = static_cast<float>(channels[4].plane(ix[k], iy[k]));
      shape.depths.at(k) = static_cast<float>(inverseDepth(corners[k].x, corners[k].y));
    }
  } else if (whole) {
    // Corner k is vertex k, on whole pixels, so the weights below come out exactly 1 there and ±0 elsewhere: each sum
    // is that vertex's term, or +0 when the term is a zero.
    for (std::size_t k = 0; k < 3; k++) {
      const double w = vertexDepth.at(k);
      const double uw = w * vertexTexel.at(k)[0];
      const double vw = w * vertexTexel.at(k)[1];
      shape.corners.at(k).u = static_cast<float>((uw == 0.0 ? 0.0 : uw) / w);
      shape.corners.at(k).v = static_cast<float>((vw == 0.0 ? 0.0 : vw) / w);
      shape.depths.at(k) = static_cast<float>(w);
      shape.colours.at(k) = cornerColours(channels[k].vertices);
    }
  } else {
    std::array<std::array<double, 3>, 3> colours{}; // by channel, then corner
    for (std::size_t k = 0; k < 3; k++) {
      const double x = corners[k].x;
      const double y = corners[k].y;
      const std::array<double, 3> weight{
          ((triangle[1].x - x) * (triangle[2].y - y) - (triangle[2].x - x) * (triangle[1].y - y)) / area,
          ((triangle[2].x - x) * (triangle[0].y - y) - (triangle[0].x - x) * (triangle[2].y - y)) / area,
          ((triangle[0].x - x) * (triangle[1].y - y) - (triangle[1].x - x) * (triangle[0].y - y)) / area};
      double w = 0.0;
      double uw = 0.0;
      double vw = 0.0;
      for (std::size_t n = 0; n < 3; n++) {
        w += weight.at(n) * vertexDepth.at(n);
        uw += weight.at(n) * vertexDepth.at(n) * vertexTexel.at(n)[0];
        vw += weight.at(n) * vertexDepth.at(n) * vertexTexel.at(n)[1];
        for (std::size_t c = 0; c < 3; c++) {
          colours.at(c).at(k) += weight.at(n) * vertexDepth.at(n) * channels[c].vertices.at(n);
        }
      }
      for (std::size_t c = 0; c < 3; c++) {
        colours.at(c).at(k) /= w;
      }
      shape.corners.at(k).u = static_cast<float>(uw / w);
      shape.corners.at(k).v = static_cast<float>(vw / w);
      shape.depths.at(k) = static_cast<float>(inverseDepth(x, y));
    }
    for (std::size_t c = 0; c < 3; c++) {
      shape.colours.at(c) = cornerColours(colours.at(c));
    }
  }
  if (depth != nullptr) {
    shape.depths.at(3) = depth->nearer;
    shape.param = std::bit_cast<std::uint32_t>(depth->back);
  }
  shape.x0 = bounds.x0 - scaledOriginX_;
  shape.y0 = bounds.y0 - scaledOriginY_;
  shape.x1 = bounds.x1 - scaledOriginX_;
  shape.y1 = bounds.y1 - scaledOriginY_;
  return bounds;
}

std::optional<RecordRect> RecordPlanner::Builder::placePatch(const TriVertex scaled[3],
                                                             const ChannelSetup *channels,
                                                             std::uint32_t texels,
                                                             const DepthPlane *depth,
                                                             const SmoothPatch &patch,
                                                             const Clip &clip) {
  const int s = scale_;
  RecordPatch drawn;
  std::uint32_t level = 1;
  for (std::size_t e = 0; e < 3; e++) {
    // A cubic cut into n chords strays about its bulge over n squared from them.
    const float bulge = patch.bulge.at(e) * static_cast<float>(s);
    const auto segments = static_cast<std::uint32_t>(
        std::clamp(std::ceil(std::sqrt(bulge / kSmoothChordError)), 1.0F, static_cast<float>(kSmoothMaxLevel)));
    drawn.edges.at(e) = segments | (patch.reversed.at(e) ? 1u << 16u : 0u);
    level = std::max(level, segments);
  }
  if (level == 1) {
    return std::nullopt;
  }
  drawn.edges[3] = level;
  const double focal = static_cast<double>(patch.focal) * s;
  const double centreX = static_cast<double>(patch.centreX) * s;
  const double centreY = static_cast<double>(patch.centreY) * s;
  drawn.projection = {static_cast<float>(focal),
                      static_cast<float>(centreX - scaledOriginX_),
                      static_cast<float>(centreY - scaledOriginY_),
                      0.0F};
  std::array<ClipPoint, 3> corners{};
  constexpr double kFar = std::numeric_limits<double>::infinity();
  double x0 = kFar;
  double y0 = kFar;
  double x1 = -kFar;
  double y1 = -kFar;
  const auto cover = [&](double x, double y) {
    x0 = std::min(x0, x);
    y0 = std::min(y0, y);
    x1 = std::max(x1, x);
    y1 = std::max(y1, y);
  };
  for (std::size_t v = 0; v < 3; v++) {
    corners.at(v) = {static_cast<double>(scaled[v].x), static_cast<double>(scaled[v].y)};
    cover(corners.at(v).x, corners.at(v).y);
  }
  // The patch lies inside its control points' hull, all in front of the eye, so on screen inside their projections'.
  for (std::size_t i = 0; i < drawn.points.size(); i++) {
    const SmoothPatch::Point &point = patch.points.at(i);
    drawn.points.at(i) = {point[0], point[1], point[2], i < 3 ? patch.nearer.at(i) : 0.0F};
    cover(centreX + (focal * point[0] / point[2]), centreY + (focal * point[1] / point[2]));
  }
  const RecordRect area{clip.x0 * s, clip.y0 * s, (clip.x1 + 1) * s, (clip.y1 + 1) * s};
  const RecordRect bounds{std::max(area.x0, static_cast<int>(floorWhole(x0)) - 1),
                          std::max(area.y0, static_cast<int>(floorWhole(y0)) - 1),
                          std::min(area.x1, static_cast<int>(ceilWhole(x1)) + 1),
                          std::min(area.y1, static_cast<int>(ceilWhole(y1)) + 1)};
  placeTriangle(corners.data(), corners.data(), channels, 0.0, 0.0, texels, depth, true);
  RecordShape &shape = plan_.shapes[static_cast<std::size_t>(plane_)].back();
  shape.kind = kShapeSmooth;
  shape.perspective |= static_cast<std::uint32_t>(plan_.patches.size()) << 1u;
  shape.x0 = bounds.x0 - scaledOriginX_;
  shape.y0 = bounds.y0 - scaledOriginY_;
  shape.x1 = bounds.x1 - scaledOriginX_;
  shape.y1 = bounds.y1 - scaledOriginY_;
  if ((shape.perspective & 1u) == 0u) {
    shape.colours = colourPlanes(channels, bounds.x0, bounds.y0);
  }
  plan_.patches.push_back(drawn);
  plan_.patchScissors.push_back(
      {area.x0 - scaledOriginX_, area.y0 - scaledOriginY_, area.x1 - scaledOriginX_, area.y1 - scaledOriginY_});
  return bounds;
}

RecordPlanner::Builder::PlaneRect RecordPlanner::Builder::planeRect(const RecordRect &rect) const {
  if (mapping_ == kMappingCropUi) {
    // A crop canvas counts its pixels in world pixels; a UI rect covers every one it touches.
    const int cell = canvases_[static_cast<std::size_t>(plane_ - 1)].worldScale;
    return PlaneRect{plane_,
                     {floorDivide(rect.x0 * scale_ - scaledOriginX_, cell),
                      floorDivide(rect.y0 * scale_ - scaledOriginY_, cell),
                      floorDivide(rect.x1 * scale_ - scaledOriginX_ + cell - 1, cell),
                      floorDivide(rect.y1 * scale_ - scaledOriginY_ + cell - 1, cell)}};
  }
  return PlaneRect{plane_, {rect.x0 - originX_, rect.y0 - originY_, rect.x1 - originX_, rect.y1 - originY_}};
}

void RecordPlanner::Builder::markWritten(const RecordRect &rect) {
  opWrites_.push_back(planeRect(rect));
}

void RecordPlanner::Builder::emit(const RecordRect &rect, std::uint32_t param) {
  const int s = scale_;
  emit(rect, {.x0 = rect.x0 * s, .y0 = rect.y0 * s, .x1 = rect.x1 * s, .y1 = rect.y1 * s, .param = param});
}

void RecordPlanner::Builder::emit(const RecordRect &written, const RecordShape &quad) {
  place(quad);
  markWritten(written);
  reaches_ = true;
}

// A margin canvas's buffer columns come from the image (planeClips), so a transfer writes the image alone.
void RecordPlanner::Builder::emitTransferRects(const WrappedRects &rects) {
  target(0);
  for (const RecordRect &rect : rects) {
    emit(rect);
  }
}

void RecordPlanner::Builder::emitCropTransferRects(const WrappedRects &rects, bool ui) {
  cropUi_ = ui;
  for (std::size_t i = 0; i < canvases_.size(); i++) {
    const RecordCanvas &canvas = canvases_[i];
    if (!canvas.crop()) {
      continue;
    }
    scale_ = ui ? canvas.uiScale : canvas.worldScale;
    target(1 + static_cast<int>(i));
    const RecordRect &shown = ui ? canvas.uiBuffer : canvas.buffer;
    for (const RecordRect &rect : rects) {
      const RecordRect inside{std::max(rect.x0, shown.x0),
                              std::max(rect.y0, shown.y0),
                              std::min(rect.x1, shown.x1),
                              std::min(rect.y1, shown.y1)};
      if (inside.x0 < inside.x1 && inside.y0 < inside.y1) {
        emit(inside);
      }
    }
  }
  cropUi_ = false;
  scale_ = plan_.scale;
  target(0);
}

void RecordPlanner::Builder::emitPlacedTransfer(const RecordRect &written, const RecordShape &quad) {
  target(0);
  emit(written, quad);
}

void RecordPlanner::Builder::commit(const RecordOp &op, bool readsDestination, std::uint32_t modelRun) {
  if (!reaches_) {
    dropOpShapes();
    opWrites_.clear();
    opReads_.clear();
    return;
  }
  reaches_ = false;
  if (!(destinationInPass && destinationOrdered)) {
    placeOps();
    if (!deferred_.ops.empty() && followsDeferred(op, readsDestination)) {
      hold(planned_, op, readsDestination, modelRun);
      commitDeferred();
      resume(planned_, 0);
      planned_.clear();
    }
    if (readsDestination && defers(op) && !samplesBatch() &&
        std::ranges::any_of(opShapes_, [this](const OpShape &shape) {
          return unseen_.at(static_cast<std::size_t>(shape.plane)).meets(shape.triangles);
        })) {
      for (const OpShape &shape : opShapes_) {
        deferredShapes_.at(static_cast<std::size_t>(shape.plane)).add(shape.triangles);
      }
      for (const PlaneRect &write : opWrites_) {
        if (write.plane == 0) {
          deferredWrites_.mark(write.rect);
        }
      }
      for (const RecordRect &read : opReads_) {
        deferredReads_.mark(read);
      }
      hold(deferred_, op, readsDestination, modelRun);
      return;
    }
  }
  commitNow(op, readsDestination, modelRun);
}

bool RecordPlanner::Builder::samplesBatch() {
  return std::ranges::any_of(opReads_,
                             [this](const RecordRect &read) {
                               return written_[0].any(read);
                             }) ||
         std::ranges::any_of(opPlaneReads_, [this](const PlaneRect &read) {
           return written_[static_cast<std::size_t>(read.plane)].any(read.rect);
         });
}

bool RecordPlanner::Builder::defers(const RecordOp &op) const {
  const std::uint32_t flags = op[kOpFlags];
  const auto kind = static_cast<RecordOpKind>(flags & kOpKindMask);
  constexpr std::uint32_t kInPlace = kOpMaskCheck | kOpDepthModel | kOpDepthObject | kOpReadBack | kOpCanvasTexels;
  return (kind == RecordOpKind::Triangle || kind == RecordOpKind::Sprite) && (flags & kOpSemi) != 0u &&
         (flags & kInPlace) == 0u && opPlaneReads_.empty() && !readBack_ &&
         std::ranges::none_of(opShapes_, [this](const OpShape &shape) {
           return plan_.shapes[static_cast<std::size_t>(shape.plane)][shape.index].kind == kShapeCover;
         });
}

bool RecordPlanner::Builder::followsDeferred(const RecordOp &op, bool readsDestination) {
  // A model's parts draw as one run, and a canvas read or a new batch takes everything before it.
  if ((op[kOpFlags] & kOpDepthModel) != 0u || !opPlaneReads_.empty() ||
      (readsDestination && !destinationInPass && !defers(op)) || samplesBatch()) {
    return true;
  }
  for (const RecordRect &read : opReads_) {
    if (deferredWrites_.any(read)) {
      return true;
    }
  }
  for (const PlaneRect &write : opWrites_) {
    if (write.plane == 0 && deferredReads_.any(write.rect)) {
      return true;
    }
  }
  return std::ranges::any_of(opShapes_, [this](const OpShape &shape) {
    const auto plane = static_cast<std::size_t>(shape.plane);
    // A patch is placed as its flat triangle, which it may bulge out of.
    return plan_.shapes[plane][shape.index].kind == kShapeSmooth || deferredShapes_.at(plane).meets(shape.triangles);
  });
}

void RecordPlanner::Builder::commitDeferred() {
  if (deferred_.ops.empty()) {
    return;
  }
  std::swap(deferred_, turn_);
  for (PlacedTriangles &plane : deferredShapes_) {
    plane.clear();
  }
  deferredWrites_.clear();
  deferredReads_.clear();
  for (std::size_t i = 0; i < turn_.ops.size(); i++) {
    resume(turn_, i);
    commitNow(turn_.ops[i].op, turn_.ops[i].readsDestination, turn_.ops[i].modelRun);
  }
  turn_.clear();
}

void RecordPlanner::Builder::hold(HeldOps &held, const RecordOp &op, bool readsDestination, std::uint32_t modelRun) {
  for (const OpShape &shape : opShapes_) {
    held.drawn.push_back(plan_.shapes[static_cast<std::size_t>(shape.plane)][shape.index]);
  }
  held.shapes.insert(held.shapes.end(), opShapes_.begin(), opShapes_.end());
  held.writes.insert(held.writes.end(), opWrites_.begin(), opWrites_.end());
  held.reads.insert(held.reads.end(), opReads_.begin(), opReads_.end());
  held.ops.push_back({.op = op,
                      .readsDestination = readsDestination,
                      .modelRun = modelRun,
                      .shapesEnd = held.shapes.size(),
                      .writesEnd = held.writes.size(),
                      .readsEnd = held.reads.size()});
  dropOpShapes();
  opWrites_.clear();
  opReads_.clear();
}

void RecordPlanner::Builder::resume(const HeldOps &held, std::size_t index) {
  const HeldOps::Entry &entry = held.ops[index];
  const HeldOps::Entry before = index == 0 ? HeldOps::Entry{} : held.ops[index - 1];
  for (std::size_t i = before.shapesEnd; i < entry.shapesEnd; i++) {
    OpShape shape = held.shapes[i];
    std::vector<RecordShape> &shapes = plan_.shapes[static_cast<std::size_t>(shape.plane)];
    shape.index = static_cast<std::uint32_t>(shapes.size());
    shapes.push_back(held.drawn[i]);
    opShapes_.push_back(shape);
  }
  opWrites_.assign(held.writes.begin() + static_cast<std::ptrdiff_t>(before.writesEnd),
                   held.writes.begin() + static_cast<std::ptrdiff_t>(entry.writesEnd));
  opReads_.assign(held.reads.begin() + static_cast<std::ptrdiff_t>(before.readsEnd),
                  held.reads.begin() + static_cast<std::ptrdiff_t>(entry.readsEnd));
}

void RecordPlanner::Builder::commitNow(const RecordOp &op, bool readsDestination, std::uint32_t modelRun) {
  bool conflict = samplesBatch();
  const bool ordered = destinationInPass && destinationOrdered;
  const bool blendsUnseen = readsDestination && !ordered;
  const bool grouped = (op[kOpFlags] & (kOpDepthTest | kOpDepthObject | kOpDepthModel | kOpDepthRead)) == kOpDepthTest;
  // Each shape's triangles placed once for every test and set below.
  if (!ordered || grouped) {
    placeOps();
  }
  if (blendsUnseen && !destinationInPass) {
    for (std::size_t i = 0; i < opShapes_.size() && !conflict; i++) {
      conflict = unseen_.at(static_cast<std::size_t>(opShapes_[i].plane)).meets(opShapes_[i].triangles);
    }
  }
  if (conflict) {
    closeBatch();
  }
  if (blendsUnseen && destinationInPass) {
    for (std::size_t i = 0; i < opShapes_.size(); i++) {
      const auto shapePlane = static_cast<std::size_t>(opShapes_[i].plane);
      if (unseen_.at(shapePlane).meets(opShapes_[i].triangles)) {
        plan_.syncs.at(shapePlane).push_back(committed_.at(shapePlane));
        unseen_.at(shapePlane).clear();
      }
    }
  }
  noteReads(op, readsDestination);
  const auto opIndex = static_cast<std::uint32_t>(plan_.ops.size());
  plan_.ops.push_back(op);
  plan_.depthRuns.push_back(grouped ? depthGroup() : modelRun);
  for (const OpShape &pending : opShapes_) {
    const auto plane = static_cast<std::size_t>(pending.plane);
    RecordShape &quad = plan_.shapes[plane][pending.index];
    quad.op = opIndex;
    committed_[plane]++;
    // A plane's pixels per native pixel of its written map.
    const int s = cropPlane(pending.plane) ? canvases_[plane - 1].worldScale : plan_.scale;
    const RecordRect reach{quad.x0 / s, quad.y0 / s, (quad.x1 + s - 1) / s, (quad.y1 + s - 1) / s};
    written_[plane].extend(reach);
    batchWrites_[plane].add(reach);
    if (!ordered) {
      unseen_.at(plane).add(pending.triangles);
    }
  }
  for (const PlaneRect &write : opWrites_) {
    written_[static_cast<std::size_t>(write.plane)].mark(write.rect);
    batchWrites_[static_cast<std::size_t>(write.plane)].add(write.rect);
    if (readBack_ && write.plane == 0 && rectsOverlap(write.rect, readBack_->pageVram)) {
      readBack_.reset();
    }
  }
  opShapes_.clear();
  opWrites_.clear();
  opReads_.clear();
}

void RecordPlanner::Builder::noteReads(const RecordOp &op, bool readsDestination) {
  for (const RecordRect &read : opReads_) {
    read_[0].mark(read);
    batchReads_[0].add(read);
  }
  for (const PlaneRect &read : opPlaneReads_) {
    read_[static_cast<std::size_t>(read.plane)].mark(read.rect);
    batchReads_[static_cast<std::size_t>(read.plane)].add(read.rect);
  }
  if (readsDestination) {
    for (const PlaneRect &write : opWrites_) {
      read_[static_cast<std::size_t>(write.plane)].mark(write.rect);
      if (!destinationInPass) {
        batchReads_[static_cast<std::size_t>(write.plane)].add(write.rect);
      }
    }
  }
  // A fill that skips rows leaves the others as they were.
  if (op[kOpFlags] != static_cast<std::uint32_t>(RecordOpKind::Fill)) {
    return;
  }
  for (const PlaneRect &write : opWrites_) {
    if (!cropPlane(write.plane) && !read_[static_cast<std::size_t>(write.plane)].any(write.rect)) {
      plan_.overwritten[static_cast<std::size_t>(write.plane)].push_back(write.rect);
    }
  }
}

std::uint32_t RecordPlanner::Builder::depthGroup() {
  bool covered = false;
  for (std::size_t i = 0; i < opShapes_.size() && !covered; i++) {
    covered = grouped_.at(static_cast<std::size_t>(opShapes_[i].plane)).meets(opShapes_[i].triangles);
  }
  if (covered) {
    closeDepthGroup();
  }
  if (!groupOpen_) {
    groupOpen_ = true;
    depthGroups_++;
  }
  for (const OpShape &shape : opShapes_) {
    grouped_.at(static_cast<std::size_t>(shape.plane)).add(shape.triangles);
  }
  return static_cast<std::uint32_t>(depthGroups_);
}

std::uint32_t RecordPlanner::Builder::modelId(std::uint32_t model) {
  auto found = std::ranges::find(models_, model);
  if (found == models_.end()) {
    models_.push_back(model);
    found = models_.end() - 1;
  }
  return static_cast<std::uint32_t>(found - models_.begin()) % kModelIds + 1u;
}

void RecordPlanner::Builder::closeDepthGroup() {
  if (!groupOpen_) {
    return;
  }
  for (PlacedTriangles &plane : grouped_) {
    plane.clear();
  }
  groupOpen_ = false;
}

void RecordPlanner::Builder::closeBatch() {
  closeDepthGroup();
  RecordBatch batch;
  bool any = false;
  for (std::size_t plane = 0; plane < kRecordPlanes; plane++) {
    const std::uint32_t end = committed_[plane];
    batch.planes[plane] = RecordPlaneBatch{batchStart_[plane], end, batchWrites_[plane], batchReads_[plane]};
    any = any || end > batchStart_[plane];
    batchStart_[plane] = end;
    written_[plane].clear();
    unseen_.at(plane).clear();
    batchReads_[plane].clear();
    batchWrites_[plane].clear();
  }
  if (any) {
    plan_.batches.push_back(batch);
  }
}

void RecordPlanner::Builder::addPrimitive(const DrawPrimitive &primitive) {
  if (coverTemplates_ > 0 && primitive.kind == PrimitiveKind::Polygon) {
    if (--coverTemplates_ == 0) {
      addCover(primitive);
    }
    return;
  }
  if (crops_) {
    // The crop canvas reads VRAM, never a capture; each crop canvas of a record shares one layer scale.
    pass_ = Pass::Crop;
    cropUi_ = primitive.ui;
    for (const RecordCanvas &canvas : canvases_) {
      if (canvas.crop()) {
        scale_ = cropUi_ ? canvas.uiScale : canvas.worldScale;
      }
    }
    addShape(primitive);
    pass_ = Pass::Main;
    cropUi_ = false;
    scale_ = plan_.scale;
  }
  sampling_ = readBackShift(primitive);
  if (sampling_ && sampling_->plane != 0) {
    plan_.sampledCanvas = sampling_->plane;
    // Every op of the primitive reads them: each batch it commits into keeps and seeds what an earlier fill left.
    target(sampling_->plane);
    opPlaneReads_.push_back(planeRect(sampling_->sampled));
    target(0);
  }
  addShape(primitive);
  addCanvasMargins(primitive);
  opPlaneReads_.clear();
  sampling_.reset();
  if (primitive.kind == PrimitiveKind::Polygon) {
    if (skyPolygons_ > 0) {
      --skyPolygons_;
    }
    surface_.reset();
    flame_.reset();
    lava_.reset();
  }
}

void RecordPlanner::Builder::addShape(const DrawPrimitive &primitive) {
  switch (primitive.kind) {
  case PrimitiveKind::Polygon:
    addPolygon(primitive);
    break;
  case PrimitiveKind::Sprite:
    addSprite(primitive);
    break;
  case PrimitiveKind::Line:
    addLine(primitive);
    break;
  }
}

void RecordPlanner::Builder::addPolygon(const DrawPrimitive &primitive) {
  const int s = scale_;
  TriVertex scaled[4];
  TriVertex native[4];
  const auto corners = std::span(primitive.vertices).first(static_cast<std::size_t>(primitive.vertexCount));
  // With a corner behind the eye, where the others lie past their words says nothing: all keep to their words.
  const bool words = std::any_of(corners.begin(), corners.end(), std::mem_fn(&present::RecordVertex::beyondWord)) &&
                     !std::all_of(corners.begin(), corners.end(), std::mem_fn(&present::RecordVertex::projected));
  for (std::size_t i = 0; i < 4; i++) {
    present::RecordVertex corner = primitive.vertices[i];
    if (words && corner.beyondWord()) {
      corner.subX = 0.0f;
      corner.subY = 0.0f;
    }
    scaled[i] = scaledVertex(corner, s);
    native[i] = scaledVertex(primitive.vertices[i], 1);
  }
  TriVertex first[3] = {scaled[0], scaled[1], scaled[2]};
  // The second triangle starts from the first's vertices before mirroredTexels moved any.
  TriVertex second[3] = {scaled[1], scaled[2], scaled[3]};
  bool offU = false;
  bool offV = false;
  if (primitive.textured) {
    mirroredTexels(first, s, offU, offV);
  }
  const bool sky = skyPolygons_ > 0;
  // The UI layer has its own scale, so it never meets the world's depth.
  const bool tested = depthTest_ != nullptr && !sky && !(pass_ == Pass::Crop && cropUi_);
  const bool flame = !sky && flame_.has_value();
  const bool lava = !sky && !flame && lavaDraws(primitive);
  RecordOp polygonOp = sky     ? skyOp(primitive)
                       : flame ? flameOp(primitive)
                       : lava  ? lavaOp(primitive)
                               : primitiveOp(primitive, RecordOpKind::Triangle);
  if (depthTest_ != nullptr && !sky && !flame && !lava) {
    if (const float shown = depthTest_->shown(primitive); shown < 1.0f) {
      polygonOp[kOpFlags] |= kOpFade;
      polygonOp[kOpShown] = static_cast<std::uint32_t>(shown * 256.0f);
    }
  }
  // A surface's triangles each take their own plane.
  const bool surface = !sky && !flame && !lava && surface_ && plan_.surface && primitive.textured &&
                       (polygonOp[kOpFlags] & (kOpReadBack | kOpReplace | kOpOutline)) == 0u;
  const auto surfaceOp = [&](const present::SurfacePlane &plane) {
    RecordOp op = polygonOp;
    op[kOpFlags] |= kOpSurface;
    op[kOpSurfaceHeight] = std::bit_cast<std::uint32_t>(plane.height);
    op[kOpSurfaceSlopeX] = std::bit_cast<std::uint32_t>(plane.slopeX);
    op[kOpSurfaceSlopeZ] = std::bit_cast<std::uint32_t>(plane.slopeZ);
    op[kOpSurfaceOwn] = std::bit_cast<std::uint32_t>(surface_->ownShare);
    op[kOpSurfaceCaustic] = std::bit_cast<std::uint32_t>(surface_->causticShare);
    op[kOpSurfaceTile] = std::bit_cast<std::uint32_t>(surface_->causticTexels);
    return op;
  };
  // A fire tests against the depth over it and writes none (record_entry_order.h), as a title's Tested draw does.
  const bool readsOnly = tested && (flame ? flameTests(primitive) : depthTest_->readsOnly(primitive));
  const std::optional<present::DepthMark> mark =
      readsOnly          ? std::optional(present::DepthMark{.order = present::DepthOrder::Tested})
      : !tested || flame ? std::nullopt
                         : depthTest_->tests(primitive);
  const PolygonSetup setup{
      .op = surface ? surfaceOp(surface_->planes[0]) : polygonOp, .mark = mark, .clips = planeClips(primitive)};
  const PolygonSetup secondSetup{
      .op = surface ? surfaceOp(surface_->planes[1]) : polygonOp, .mark = mark, .clips = setup.clips};
  const bool readsDestination = !sky && (flame || opReadsDestination(polygonOp));
  modelRun_ = 0;
  const auto opOf = [](const PolygonSetup &triangle, std::uint32_t flags) {
    RecordOp op = triangle.op;
    op[kOpFlags] = flags;
    return op;
  };
  const std::optional<std::uint32_t> firstFlags = addTriangle(first, native, primitive, setup, 0, offU, offV);
  if (primitive.vertexCount == 4) {
    if (primitive.textured) {
      mirroredTexels(second, s, offU, offV);
    }
    const OpParts parts{opShapes_.size(), opWrites_.size(), opReads_.size()};
    const std::optional<std::uint32_t> secondFlags =
        addTriangle(second, native + 1, primitive, secondSetup, 1, offU, offV);
    if (firstFlags && secondFlags) {
      const RecordOp firstOp = opOf(setup, *firstFlags);
      // One op for the quad, unless its triangles differ or must be told apart. Their ops differ past their flags only
      // as a surface's two planes.
      const bool same = *firstFlags == *secondFlags && (!surface || setup.op == secondSetup.op);
      if (!same || secondFollowsFirst(firstOp, readsDestination, parts)) {
        commitApart(firstOp, opOf(secondSetup, *secondFlags), readsDestination, modelRun_, parts);
      } else {
        reaches_ = true;
        commit(firstOp, readsDestination, modelRun_);
      }
      return;
    }
    if (secondFlags) {
      reaches_ = true;
      commit(opOf(secondSetup, *secondFlags), readsDestination, modelRun_);
      return;
    }
  }
  if (firstFlags) {
    reaches_ = true;
    commit(opOf(setup, *firstFlags), readsDestination, modelRun_);
  }
}

void RecordPlanner::Builder::addCoverScene(const present::CoverScene &scene) {
  coverTemplates_ = scene.templates;
  coverView_ = covers_ != nullptr ? covers_->find(scene.view) : nullptr;
}

void RecordPlanner::Builder::placeCover(const RecordDrawState &state,
                                        const std::shared_ptr<const present::CoverView> &view) {
  const int s = scale_;
  for (const PlaneClip &planeClip : planeClips(state)) {
    const Clip &clip = planeClip.clip;
    const RecordRect reach{clip.x0, clip.y0, clip.x1 + 1, clip.y1 + 1};
    if (reach.x0 >= reach.x1 || reach.y0 >= reach.y1) {
      continue;
    }
    target(planeClip.plane);
    RecordShape &shape = addOpShape(true);
    shape = RecordShape{.x0 = reach.x0 * s - scaledOriginX_,
                        .y0 = reach.y0 * s - scaledOriginY_,
                        .x1 = reach.x1 * s - scaledOriginX_,
                        .y1 = reach.y1 * s - scaledOriginY_,
                        .param = static_cast<std::uint32_t>(plan_.covers.size()),
                        .mapping = mapping_,
                        .kind = kShapeCover};
    shape.corners[0] = {.x = static_cast<float>(s),
                        .y = static_cast<float>((state.offsetX * s) - scaledOriginX_),
                        .u = static_cast<float>((state.offsetY * s) - scaledOriginY_)};
    plan_.covers.push_back({.view = view,
                            .left = static_cast<float>(reach.x0 - state.offsetX),
                            .right = static_cast<float>(reach.x1 - state.offsetX)});
    markWritten(reach);
    reaches_ = true;
  }
  target(0);
}

void RecordPlanner::Builder::addCover(const DrawPrimitive &primitive) {
  const std::shared_ptr<const present::CoverView> view = std::exchange(coverView_, nullptr);
  // Cover stands in the scene by its depth alone: with no depth it is not drawn.
  const std::optional<present::DepthMark> mark = depthTest_ != nullptr ? depthTest_->tests(primitive) : std::nullopt;
  if (!view || view->runs.empty() || !mark) {
    return;
  }
  RecordOp op = primitiveOp(primitive, RecordOpKind::Triangle);
  op[kOpFlags] |= kOpDepthTest | kOpDepthObject;
  if (plan_.shadow != nullptr && mark->shadowed) {
    op[kOpFlags] |= kOpShadow | kOpStanding;
  }
  if (crops_) {
    pass_ = Pass::Crop;
    for (const RecordCanvas &canvas : canvases_) {
      if (canvas.crop()) {
        scale_ = canvas.worldScale;
      }
    }
    placeCover(primitive.state, view);
    pass_ = Pass::Main;
    scale_ = plan_.scale;
  }
  placeCover(primitive.state, view);
  if (!reaches_) {
    return;
  }
  commit(op, false, 0);
}

bool RecordPlanner::Builder::secondFollowsFirst(const RecordOp &op, bool readsDestination, const OpParts &second) {
  for (std::size_t w = 0; w < second.writes; w++) {
    const PlaneRect &write = opWrites_[w];
    if (write.plane == 0) {
      for (std::size_t r = second.reads; r < opReads_.size(); r++) {
        if (rectsOverlap(write.rect, opReads_[r])) {
          return true;
        }
      }
    }
    for (const PlaneRect &read : opPlaneReads_) {
      if (read.plane == write.plane && rectsOverlap(write.rect, read.rect)) {
        return true;
      }
    }
  }
  const bool grouped = (op[kOpFlags] & (kOpDepthTest | kOpDepthObject | kOpDepthModel | kOpDepthRead)) == kOpDepthTest;
  const bool blendsUnseen = readsDestination && !(destinationInPass && destinationOrdered);
  if (!grouped && !blendsUnseen) {
    return false;
  }
  placeOps();
  for (std::size_t a = 0; a < second.shapes; a++) {
    for (std::size_t b = second.shapes; b < opShapes_.size(); b++) {
      if (opShapes_[a].plane != opShapes_[b].plane) {
        continue;
      }
      if (placed_.meets(opShapes_[a].triangles, opShapes_[b].triangles)) {
        return true;
      }
    }
  }
  return false;
}

void RecordPlanner::Builder::placeOps() {
  for (OpShape &shape : opShapes_) {
    if (!shape.placed) {
      shape.triangles = placed_.place(plan_.shapes[static_cast<std::size_t>(shape.plane)][shape.index], shape.whole);
      shape.placed = true;
    }
  }
}

void RecordPlanner::Builder::commitApart(const RecordOp &firstOp,
                                         const RecordOp &secondOp,
                                         bool readsDestination,
                                         std::uint32_t modelRun,
                                         const OpParts &second) {
  const auto split = [](auto &from, auto &held, std::size_t at) {
    held.assign(std::make_move_iterator(from.begin() + static_cast<std::ptrdiff_t>(at)),
                std::make_move_iterator(from.end()));
    from.erase(from.begin() + static_cast<std::ptrdiff_t>(at), from.end());
  };
  split(opShapes_, heldShapes_, second.shapes);
  // Its shapes leave the plan too: the first may be deferred, or others committed before it.
  heldDrawn_.clear();
  for (const OpShape &shape : heldShapes_) {
    heldDrawn_.push_back(plan_.shapes[static_cast<std::size_t>(shape.plane)][shape.index]);
  }
  for (const OpShape &shape : heldShapes_) {
    plan_.shapes[static_cast<std::size_t>(shape.plane)].pop_back();
  }
  split(opWrites_, heldWrites_, second.writes);
  split(opReads_, heldReads_, second.reads);
  reaches_ = true;
  commit(firstOp, readsDestination, modelRun);
  std::swap(opShapes_, heldShapes_);
  for (std::size_t i = 0; i < opShapes_.size(); i++) {
    std::vector<RecordShape> &shapes = plan_.shapes[static_cast<std::size_t>(opShapes_[i].plane)];
    opShapes_[i].index = static_cast<std::uint32_t>(shapes.size());
    shapes.push_back(heldDrawn_[i]);
  }
  std::swap(opWrites_, heldWrites_);
  std::swap(opReads_, heldReads_);
  reaches_ = true;
  commit(secondOp, readsDestination, modelRun);
}

std::optional<std::uint32_t> RecordPlanner::Builder::addTriangle(const TriVertex scaled[3],
                                                                 const TriVertex native[3],
                                                                 const DrawPrimitive &primitive,
                                                                 const PolygonSetup &polygon,
                                                                 int firstVertex,
                                                                 bool offU,
                                                                 bool offV) {
  const int s = scale_;
  const bool projected = s > 1 && projectedWhole(primitive, firstVertex);
  if (!projected && (!withinVramSpan(scaled, s) || !withinVramSpan(native, 1))) {
    return std::nullopt;
  }
  const std::optional<TriangleFrame> frame = frameTriangle(scaled);
  if (!frame) {
    return std::nullopt;
  }
  std::uint32_t flags = polygon.op[kOpFlags];
  if (const std::optional<present::DepthMark> &mark = polygon.mark;
      mark && mark->order == present::DepthOrder::Tested) {
    flags |= kOpDepthRead;
  } else if (mark) {
    flags |= kOpDepthTest | (mark->order == present::DepthOrder::Object  ? kOpDepthObject
                             : mark->order == present::DepthOrder::Model ? kOpDepthModel
                             : mark->order == present::DepthOrder::Solid ? kOpDepthRead
                                                                         : 0u);
    if (plan_.shadow != nullptr && mark->shadowed && sharesNearer(primitive, firstVertex)) {
      flags |= kOpShadow;
    }
    if (mark->order == present::DepthOrder::Model) {
      modelRun_ = modelId(mark->model);
    }
  }
  // psx-spx: vertex positions are signed 11-bit, so the triangle draws moved by the wrap of its top-left corner. A
  // margin canvas continues the picture past VRAM's columns instead.
  const std::int64_t half = static_cast<std::int64_t>(kVramWidth) * s;
  const std::int32_t minX = std::min({scaled[0].x, scaled[1].x, scaled[2].x});
  const std::int32_t minY = std::min({scaled[0].y, scaled[1].y, scaled[2].y});
  const std::int32_t maxX = std::max({scaled[0].x, scaled[1].x, scaled[2].x});
  const std::int32_t maxY = std::max({scaled[0].y, scaled[1].y, scaled[2].y});
  const std::int64_t wrapY = projected ? 0 : wrapSigned(minY, half) - minY;
  const auto wrapXOn = [&](const PlaneClip &planeClip) {
    return projected || unwraps(planeClip.plane) ? 0 : wrapSigned(minX, half) - minX;
  };
  // Wholly past one side of a clip, it leaves nothing there.
  const auto reaches = [&](const PlaneClip &planeClip) {
    const Clip &clip = planeClip.clip;
    const std::int64_t wrapX = wrapXOn(planeClip);
    return maxX + wrapX >= std::int64_t{clip.x0} * s && minX + wrapX <= std::int64_t{clip.x1 + 1} * s &&
           maxY + wrapY >= std::int64_t{clip.y0} * s && minY + wrapY <= std::int64_t{clip.y1 + 1} * s;
  };
  // Most triangles a title sends past the draw area reach no plane; they need no interpolants.
  if (std::none_of(polygon.clips.begin(), polygon.clips.end(), reaches)) {
    return std::nullopt;
  }
  const std::size_t readsFrom = opReads_.size();
  const TriVertex &anchor = frame->anchor;
  // Each interpolant starts at the anchor's value plus a bias in 1/4096 steps: half a step for colour; for u and v
  // half a target pixel's texel, and a mirrored blit's offset to the far side of its texel. All are 8.24 fixed point.
  const auto halfTexel = static_cast<std::uint32_t>(2048 / s);
  const auto farSide = static_cast<std::uint32_t>(4096 - 4096 / s);
  const ChannelFrame edges{.x1 = scaled[1].x - scaled[0].x,
                           .y1 = scaled[1].y - scaled[0].y,
                           .x2 = scaled[2].x - scaled[0].x,
                           .y2 = scaled[2].y - scaled[0].y,
                           .area = frame->area};
  const std::uint32_t biasU = halfTexel + (offU ? farSide : 0u);
  const std::uint32_t biasV = halfTexel + (offV ? farSide : 0u);
  const ChannelSetup channels[5] = {
      setupChannel<&TriVertex::r>(scaled, edges, anchor, 2048u, primitive.gouraud),
      setupChannel<&TriVertex::g>(scaled, edges, anchor, 2048u, primitive.gouraud),
      setupChannel<&TriVertex::b>(scaled, edges, anchor, 2048u, primitive.gouraud),
      setupChannel<&TriVertex::u, &TriVertex::fu>(scaled, edges, anchor, biasU, primitive.textured),
      setupChannel<&TriVertex::v, &TriVertex::fv>(scaled, edges, anchor, biasV, primitive.textured)};

  const auto shiftY = static_cast<double>(wrapY);
  // The texels the polygon samples: from its vertices' lowest to one short of their highest, as DuckStation limits
  // them, so an edge pixel the hardware covers past the console's walk repeats the polygon's own texel.
  const auto texelLimits = [&](std::int32_t TriVertex::*channel, float TriVertex::*fraction) {
    if (scaled[0].*fraction == 0.0f && scaled[1].*fraction == 0.0f && scaled[2].*fraction == 0.0f) {
      // Whole texels, as the general form gives them.
      const std::int32_t low = std::min({scaled[0].*channel, scaled[1].*channel, scaled[2].*channel});
      std::int32_t high = std::max({scaled[0].*channel, scaled[1].*channel, scaled[2].*channel});
      high -= high > low ? 1 : 0;
      return static_cast<std::uint32_t>(low & 0xFF) | (static_cast<std::uint32_t>(high & 0xFF) << 8);
    }
    const auto at = [&](int v) {
      return static_cast<double>(scaled[v].*channel) + static_cast<double>(scaled[v].*fraction);
    };
    const auto low = static_cast<std::int32_t>(floorWhole(std::min({at(0), at(1), at(2)})));
    auto high = static_cast<std::int32_t>(ceilWhole(std::max({at(0), at(1), at(2)})));
    high -= high > low ? 1 : 0;
    return static_cast<std::uint32_t>(low & 0xFF) | (static_cast<std::uint32_t>(high & 0xFF) << 8);
  };
  const std::uint32_t texels =
      texelLimits(&TriVertex::u, &TriVertex::fu) | (texelLimits(&TriVertex::v, &TriVertex::fv) << 16);
  std::optional<DepthPlane> plane;
  if (polygon.mark) {
    plane = depthPlane(primitive, firstVertex, *polygon.mark, scaled, s);
  } else if (perspective_ && (primitive.textured || primitive.gouraud) && skyPolygons_ == 0 &&
             slopes(primitive, firstVertex)) {
    // Its texels and colours need its depths, whether or not it tests them.
    plane = depthPlane(primitive, firstVertex, present::DepthMark{}, scaled, s);
  }
  // A smoothed model's triangle in place, unwrapped: sky and crop canvases draw flat.
  const SmoothPatch *patch = wrapY == 0 && skyPolygons_ == 0 ? smoothing_.patch(entry, firstVertex) : nullptr;
  for (const PlaneClip &planeClip : polygon.clips) {
    if (!reaches(planeClip)) {
      continue;
    }
    const Clip &clip = planeClip.clip;
    target(planeClip.plane);
    const std::int64_t wrapX = wrapXOn(planeClip);
    if (patch != nullptr && wrapX == 0 && mapping_ == kMappingPlane) {
      if (const std::optional<RecordRect> bounds =
              placePatch(scaled, channels, texels, plane ? &*plane : nullptr, *patch, clip)) {
        markWritten(nativeReach(*bounds, s));
        reaches_ = true;
        continue;
      }
    }
    const auto shiftX = static_cast<double>(wrapX);
    ClipPolygon polygon{};
    for (std::size_t v = 0; v < 3; v++) {
      polygon.at(v) = {scaled[v].x + shiftX, scaled[v].y + shiftY};
    }
    const std::array<ClipPoint, 3> triangle{polygon[0], polygon[1], polygon[2]};
    // Inside its clip it is drawn uncut, its corners the vertices' whole target pixels. A cut never gives back the
    // triangle: the corner past a side is gone.
    const bool whole = minX + wrapX >= std::int64_t{clip.x0} * s && maxX + wrapX <= std::int64_t{clip.x1 + 1} * s &&
                       minY + wrapY >= std::int64_t{clip.y0} * s && maxY + wrapY <= std::int64_t{clip.y1 + 1} * s;
    const int corners = whole ? 3
                              : clipPolygon(polygon,
                                            3,
                                            clip.x0 * s,
                                            clip.y0 * s,
                                            (clip.x1 + 1) * static_cast<double>(s),
                                            (clip.y1 + 1) * static_cast<double>(s));
    for (int k = 1; k + 1 < corners; k++) {
      const ClipPoint fan[3] = {
          polygon[0], polygon.at(static_cast<std::size_t>(k)), polygon.at(static_cast<std::size_t>(k) + 1)};
      // The native pixels its bounds reach: a batch, sync or read test may only over-count them.
      const RecordRect bounds =
          placeTriangle(fan, triangle.data(), channels, shiftX, shiftY, texels, plane ? &*plane : nullptr, whole);
      markWritten(nativeReach(bounds, s));
      reaches_ = true;
    }
  }
  target(0);
  if (primitive.textured && (!sampling_ || sampling_->plane != 0)) {
    // Every covered pixel lies within a pixel of the vertices' hull, where the interpolant is linear.
    TexelRange ranges[2];
    for (int c = 3; c < 5; c++) {
      const auto dx = static_cast<std::int64_t>(static_cast<std::int32_t>(channels[c].dx));
      const auto dy = static_cast<std::int64_t>(static_cast<std::int32_t>(channels[c].dy));
      std::int64_t low = INT64_MAX;
      std::int64_t high = INT64_MIN;
      for (int v = 0; v < 3; v++) {
        const std::int64_t at = static_cast<std::int64_t>(channels[c].origin) + dx * scaled[v].x + dy * scaled[v].y;
        low = std::min(low, at);
        high = std::max(high, at);
      }
      const std::int64_t pad = std::llabs(dx) + std::llabs(dy) + 1;
      low -= pad;
      high += pad;
      TexelRange &range = ranges[c - 3];
      if ((low >> 32) != (high >> 32)) {
        range.all();
      } else {
        range.cover(static_cast<int>((static_cast<std::uint64_t>(low) & 0xFFFFFFFFull) >> 24));
        range.cover(static_cast<int>((static_cast<std::uint64_t>(high) & 0xFFFFFFFFull) >> 24));
      }
    }
    textureReads(primitive.state, ranges[0], ranges[1]);
  }
  if (!std::exchange(reaches_, false)) {
    opReads_.resize(readsFrom);
    return std::nullopt;
  }
  return flags;
}

// A sprite (psx-spx GP0(60h..7Fh)): one texel a pixel, stepping back along a flipped axis (GP0(E1h) bits 12, 13). The
// op keeps the unclipped origin; u and v wrap at 256 either way.
void RecordPlanner::Builder::addSprite(const DrawPrimitive &primitive) {
  const present::RecordVertex &vertex = primitive.vertices[0];
  std::uint8_t u = 0;
  std::uint8_t v = 0;
  int uIncrement = 1;
  int vIncrement = 1;
  if (primitive.textured) {
    u = vertex.u;
    v = vertex.v;
    if (primitive.flipX) {
      uIncrement = -1;
      // An X-flipped sprite starts from an odd u (bench.py check).
      u |= 1;
    }
    if (primitive.flipY) {
      vIncrement = -1;
    }
  }
  TexelRange uRange;
  TexelRange vRange;
  const auto texels = [](TexelRange &range, int first, int count, int increment) {
    const int last = first + (count - 1) * increment;
    if (last < 0 || last > 255) {
      range.all();
    } else {
      range.cover(first);
      range.cover(last);
    }
  };
  // The sprite moves whole by its place; native scale keeps the guest's pixels.
  const int s = scale_;
  const std::int32_t shiftX = placeOffset(vertex.subX, s);
  const std::int32_t shiftY = placeOffset(vertex.subY, s);
  for (const PlaneClip &planeClip : planeClips(primitive)) {
    const Clip &clip = planeClip.clip;
    // A canvas continues the picture past VRAM's columns, where the 11-bit position wrapped; u repeats every 256.
    const int unwrapped = vertex.x + 2 * kVramWidth;
    const int x = unwraps(planeClip.plane) && unwrapped <= clip.x1 ? unwrapped : vertex.x;
    const RecordRect covered{std::max(x * s + shiftX, clip.x0 * s),
                             std::max(vertex.y * s + shiftY, clip.y0 * s),
                             std::min((x + primitive.width) * s + shiftX, (clip.x1 + 1) * s),
                             std::min((vertex.y + primitive.height) * s + shiftY, (clip.y1 + 1) * s)};
    if (covered.x1 <= covered.x0 || covered.y1 <= covered.y0) {
      continue;
    }
    target(planeClip.plane);
    place({.x0 = covered.x0, .y0 = covered.y0, .x1 = covered.x1, .y1 = covered.y1});
    markWritten(nativeReach(covered, s));
    reaches_ = true;
    if (primitive.textured) {
      const int xStart = floorDivide(covered.x0 - shiftX, s);
      const int yStart = floorDivide(covered.y0 - shiftY, s);
      const auto u0 = static_cast<std::uint8_t>(u + (xStart - vertex.x) * uIncrement);
      const auto v0 = static_cast<std::uint8_t>(v + (yStart - vertex.y) * vIncrement);
      texels(uRange, u0, floorDivide(covered.x1 - 1 - shiftX, s) + 1 - xStart, uIncrement);
      texels(vRange, v0, floorDivide(covered.y1 - 1 - shiftY, s) + 1 - yStart, vIncrement);
    }
  }
  target(0);
  RecordOp op = primitiveOp(primitive, RecordOpKind::Sprite);
  op[kOpOriginX] = static_cast<std::uint32_t>(vertex.x);
  op[kOpOriginY] = static_cast<std::uint32_t>(vertex.y);
  op[kOpSourceX] = u;
  op[kOpSourceY] = v;
  op[kOpShiftX] = static_cast<std::uint32_t>(shiftX);
  op[kOpShiftY] = static_cast<std::uint32_t>(shiftY);
  // A canvas read sees the batch's snapshot, as a VRAM read does.
  if (primitive.textured && (!sampling_ || sampling_->plane != 0)) {
    textureReads(primitive.state, uRange, vRange);
  }
  commit(op, opReadsDestination(op));
}

// A line's pixels, each drawn as a single-pixel rect. psx-spx GPU "Render Line Commands": a line whose ends lie 1024 or
// more columns, or 512 or more rows, apart is not drawn. The console steps one pixel at a time along the longer axis
// from the left end: x and y in 32.32 fixed point from that end's pixel centre, less 1024 in x and, on a rising line,
// in y; colour in 12-bit fractions from half a step, its step truncated toward zero (bench.py check).
void RecordPlanner::Builder::addLine(const DrawPrimitive &primitive) {
  present::RecordVertex p0 = primitive.vertices[0];
  present::RecordVertex p1 = primitive.vertices[1];
  const int deltaX = std::abs(p1.x - p0.x);
  const int deltaY = std::abs(p1.y - p0.y);
  if (deltaX >= kVramWidth || deltaY >= kVramHeight) {
    return;
  }
  lines_++;
  const int steps = std::max(deltaX, deltaY);
  if (p0.x > p1.x && steps != 0) {
    std::swap(p0, p1);
  }
  const std::int64_t stepX = steps == 0 ? 0 : lineStep(p1.x - p0.x, steps);
  const std::int64_t stepY = steps == 0 ? 0 : lineStep(p1.y - p0.y, steps);
  constexpr std::uint64_t kHalfPixel = 1ull << 31;
  const std::uint64_t startX = (static_cast<std::uint64_t>(static_cast<std::int64_t>(p0.x)) << 32) + kHalfPixel - 1024;
  const std::uint64_t startY =
      (static_cast<std::uint64_t>(static_cast<std::int64_t>(p0.y)) << 32) + kHalfPixel - (stepY < 0 ? 1024u : 0u);
  // A channel's value at step i, 12-bit fraction.
  const auto channel = [&](std::int32_t from, std::int32_t to) {
    const std::int32_t step = steps == 0 || !primitive.gouraud
                                  ? 0
                                  : static_cast<std::int32_t>(static_cast<std::uint32_t>(to - from) << 12) / steps;
    return [start = (static_cast<std::uint32_t>(from) << 12) + 2048u, step](int i) {
      return static_cast<std::uint8_t>((start + static_cast<std::uint32_t>(step) * static_cast<std::uint32_t>(i)) >>
                                       12);
    };
  };
  const auto red = channel(p0.r, p1.r);
  const auto green = channel(p0.g, p1.g);
  const auto blue = channel(p0.b, p1.b);
  const PlaneClips clips = planeClips(primitive);
  const int s = scale_;
  for (int i = 0; i <= steps; i++) {
    // Each native pixel of the walk drawn at the line's place there.
    const float along = steps == 0 ? 0.0f : static_cast<float>(i) / static_cast<float>(steps);
    const std::int32_t shiftX = placeOffset(p0.subX + (p1.subX - p0.subX) * along, s);
    const std::int32_t shiftY = placeOffset(p0.subY + (p1.subY - p0.subY) * along, s);
    const std::uint64_t x = startX + static_cast<std::uint64_t>(stepX) * static_cast<std::uint64_t>(i);
    const std::uint64_t y = startY + static_cast<std::uint64_t>(stepY) * static_cast<std::uint64_t>(i);
    const int px = static_cast<int>((x >> 32) & 2047u);
    const auto unwrappedX = static_cast<int>(static_cast<std::int64_t>(x) >> 32);
    const int py = static_cast<int>((y >> 32) & 2047u);
    const std::uint32_t cr = primitive.gouraud ? red(i) : p0.r;
    const std::uint32_t cg = primitive.gouraud ? green(i) : p0.g;
    const std::uint32_t cb = primitive.gouraud ? blue(i) : p0.b;
    const std::uint32_t colour = cr | (cg << 8) | (cb << 16);
    for (const PlaneClip &planeClip : clips) {
      // A canvas continues the picture past VRAM's columns, where the 11-bit position would wrap.
      const int nx = unwraps(planeClip.plane) ? unwrappedX : px;
      const int ny = unwraps(planeClip.plane) ? ((py ^ 1024) - 1024) : py;
      const Clip &clip = planeClip.clip;
      if (nx >= clip.x0 && nx <= clip.x1 && ny >= clip.y0 && ny <= clip.y1) {
        target(planeClip.plane);
        const RecordShape quad{.x0 = std::max(nx * s + shiftX, clip.x0 * s),
                               .y0 = std::max(ny * s + shiftY, clip.y0 * s),
                               .x1 = std::min((nx + 1) * s + shiftX, (clip.x1 + 1) * s),
                               .y1 = std::min((ny + 1) * s + shiftY, (clip.y1 + 1) * s),
                               .param = colour};
        if (quad.x0 < quad.x1 && quad.y0 < quad.y1) {
          place(quad);
        }
        markWritten({nx, ny, nx + 1, ny + 1});
        reaches_ = true;
      }
    }
  }
  target(0);
  const RecordOp op = primitiveOp(primitive, RecordOpKind::LinePixel);
  commit(op, opReadsDestination(op));
}

void RecordPlanner::Builder::addCanvasMargins(const DrawPrimitive &primitive) {
  // A flat colour, or the captured picture, which the margin holds too.
  const bool placeFree = !primitive.gouraud && (!primitive.textured || sampling_);
  if (!placeFree || std::ranges::all_of(canvases_, &RecordCanvas::crop)) {
    return;
  }
  const std::optional<AxisRectangle> flat = axisRectangle(primitive);
  if (!flat || flat->subX0 != 0.0f || flat->subX1 != 0.0f) {
    return;
  }
  const RecordRect &rect = flat->rect;
  const int s = plan_.scale;
  for (const PlaneClip &planeClip : planeClips(primitive)) {
    if (planeClip.plane == 0 || cropPlane(planeClip.plane)) {
      continue;
    }
    const RecordCanvas &canvas = canvases_[static_cast<std::size_t>(planeClip.plane - 1)];
    const Clip &clip = planeClip.clip;
    // The margins share the rectangle's rows at this scale, a placed edge's fraction included.
    const int y0 = std::max(scaledCoordinate(rect.y0, flat->subY0, s), clip.y0 * s);
    const int y1 = std::min(scaledCoordinate(rect.y1, flat->subY1, s), (clip.y1 + 1) * s);
    const bool reachesLeft = rect.x0 <= canvas.buffer.x0;
    const bool reachesRight = rect.x1 >= canvas.buffer.x1;
    const bool spans = reachesLeft && reachesRight;
    const bool leftEdge = sampling_ ? reachesLeft : spans;
    const bool rightEdge = sampling_ ? reachesRight : spans;
    if ((!leftEdge && !rightEdge) || y0 >= y1) {
      continue;
    }
    const int rowFirst = y0 / s;
    const int rowEnd = (y1 + s - 1) / s;
    target(planeClip.plane);
    int left = std::max(canvas.buffer.x0 - canvas.left, clip.x0);
    int right = std::min(canvas.buffer.x1 + canvas.right, clip.x1 + 1);
    if (sampling_) {
      left = std::max(left, sampling_->captured.x0 - sampling_->x);
      right = std::min(right, sampling_->captured.x1 - sampling_->x);
    }
    // The primitive draws its own columns; the margin continues from its edge.
    const int leftEnd = std::min(canvas.buffer.x0, rect.x0);
    const int rightStart = std::max(canvas.buffer.x1, rect.x1);
    if (leftEdge && left < leftEnd) {
      emit({left, rowFirst, leftEnd, rowEnd}, {left * s, y0, leftEnd * s, y1});
    }
    if (rightEdge && right > rightStart) {
      emit({rightStart, rowFirst, right, rowEnd}, {rightStart * s, y0, right * s, y1});
    }
  }
  target(0);
  if (reaches_) {
    const RecordOp op = primitiveOp(primitive, RecordOpKind::Sprite);
    commit(op, opReadsDestination(op));
  }
}

void RecordPlanner::Builder::addFill(const present::VramFill &fill) {
  commitDeferred();
  const WrappedRects rects = wrappedRects({fill.x, fill.y, fill.width, fill.height});
  emitTransferRects(rects);
  emitCropTransferRects(rects, false);
  // A fill across the buffer's columns clears the canvas's whole width on those rows.
  emitSpanningMargins(rects);
  RecordOp op{};
  op[kOpFlags] = static_cast<std::uint32_t>(RecordOpKind::Fill);
  op[kOpColour] = fill.value;
  commit(op, false);
}

void RecordPlanner::Builder::addRecolour(const present::Recolour &recolour) {
  commitDeferred();
  const WrappedRects rects = wrappedRects({recolour.x, recolour.y, recolour.width, recolour.height});
  emitTransferRects(rects);
  emitCropTransferRects(rects, false);
  emitSpanningMargins(rects);
  RecordOp op{};
  op[kOpFlags] = static_cast<std::uint32_t>(RecordOpKind::Recolour);
  std::ranges::copy(recolour.weights, op.begin() + kRecolourWeights);
  op[kRecolourShift] = recolour.shift;
  commit(op, true);
}

void RecordPlanner::Builder::emitSpanningMargins(const WrappedRects &rects) {
  for (std::size_t i = 0; i < canvases_.size(); i++) {
    const RecordCanvas &canvas = canvases_[i];
    if (canvas.crop()) {
      continue;
    }
    target(1 + static_cast<int>(i));
    for (const RecordRect &rect : rects) {
      const int y0 = std::max(rect.y0, canvas.buffer.y0);
      const int y1 = std::min(rect.y1, canvas.buffer.y1);
      if (rect.x0 <= canvas.buffer.x0 && rect.x1 >= canvas.buffer.x1 && y0 < y1) {
        emit({canvas.buffer.x0 - canvas.left, y0, canvas.buffer.x0, y1});
        emit({canvas.buffer.x1, y0, canvas.buffer.x1 + canvas.right, y1});
      }
    }
  }
  target(0);
}

void RecordPlanner::Builder::addCopy(const present::VramCopy &copy) {
  commitDeferred();
  RecordOp op{};
  op[kOpFlags] = static_cast<std::uint32_t>(RecordOpKind::Copy) | (copy.maskCheck ? kOpMaskCheck : 0u) |
                 (copy.maskSet ? kOpMaskSet : 0u);
  const bool overlapping = RingRun{copy.srcX, copy.width}.overlaps({copy.dstX, copy.width}, kVramWidth) &&
                           RingRun{copy.srcY, copy.height}.overlaps({copy.dstY, copy.height}, kVramHeight);
  // `dst` is the written rect; `src` the origin it reads from.
  const auto copyPart = [&](VramPoint src, VramRect dst) {
    emitTransferRects(wrappedRects(dst));
    emitCropTransferRects(wrappedRects(dst), false);
    for (const RecordRect &rect : wrappedRects({src.x, src.y, dst.width, dst.height})) {
      opReads_.push_back(rect);
    }
    op[kOpOriginX] = static_cast<std::uint32_t>(positiveMod(dst.x, kVramWidth));
    op[kOpOriginY] = static_cast<std::uint32_t>(positiveMod(dst.y, kVramHeight));
    op[kOpSourceX] = static_cast<std::uint32_t>(positiveMod(src.x, kVramWidth));
    op[kOpSourceY] = static_cast<std::uint32_t>(positiveMod(src.y, kVramHeight));
    commit(op, copy.maskCheck);
  };
  const present::CopyPlace &place = copy.place;
  if (!overlapping && place != present::CopyPlace{}) {
    const int s = plan_.scale;
    const RecordShape quad{.x0 = scaledCoordinate(copy.dstX, place.dstX, s),
                           .y0 = scaledCoordinate(copy.dstY, place.dstY, s),
                           .x1 = scaledCoordinate(copy.dstX + copy.width, place.dstX + place.width, s),
                           .y1 = scaledCoordinate(copy.dstY + copy.height, place.dstY + place.height, s)};
    if (quad.x1 <= quad.x0 || quad.y1 <= quad.y0) {
      return;
    }
    const RecordRect written = nativeReach({quad.x0, quad.y0, quad.x1, quad.y1}, s);
    const std::int32_t readX = scaledCoordinate(copy.srcX, place.srcX, s);
    const std::int32_t readY = scaledCoordinate(copy.srcY, place.srcY, s);
    const RecordRect read = nativeReach({readX, readY, readX + quad.x1 - quad.x0, readY + quad.y1 - quad.y0}, s);
    if (!insideVram(written) || !insideVram(read)) {
      copyPart({copy.srcX, copy.srcY}, {copy.dstX, copy.dstY, copy.width, copy.height});
      return;
    }
    emitPlacedTransfer(written, quad);
    // A crop canvas takes the copy's whole pixels.
    emitCropTransferRects(wrappedRects({copy.dstX, copy.dstY, copy.width, copy.height}), false);
    opReads_.push_back(read);
    op[kOpOriginX] = static_cast<std::uint32_t>(copy.dstX);
    op[kOpOriginY] = static_cast<std::uint32_t>(copy.dstY);
    op[kOpSourceX] = static_cast<std::uint32_t>(copy.srcX);
    op[kOpSourceY] = static_cast<std::uint32_t>(copy.srcY);
    op[kOpShiftX] = static_cast<std::uint32_t>(placeOffset(place.srcX, s) - placeOffset(place.dstX, s));
    op[kOpShiftY] = static_cast<std::uint32_t>(placeOffset(place.srcY, s) - placeOffset(place.dstY, s));
    commit(op, copy.maskCheck);
    return;
  }
  if (!overlapping) {
    copyPart({copy.srcX, copy.srcY}, {copy.dstX, copy.dstY, copy.width, copy.height});
    return;
  }
  // A copy runs row by row, 128 pixels at a time (VramMirror::copy); an overlapping copy sees its own writes.
  constexpr int kChunk = 128;
  for (int row = 0; row < copy.height; row++) {
    for (int column = 0; column < copy.width; column += kChunk) {
      const int width = std::min(kChunk, copy.width - column);
      copyPart({copy.srcX + column, copy.srcY + row}, {copy.dstX + column, copy.dstY + row, width, 1});
    }
  }
}

void RecordPlanner::Builder::addUpload(const present::VramUpload &upload) {
  commitDeferred();
  emitTransferRects(wrappedRects({upload.x, upload.y, upload.width, upload.height}));
  // An uploaded picture (a movie frame) was authored for 4:3; a resync's whole-VRAM upload is the world's.
  emitCropTransferRects(wrappedRects({upload.x, upload.y, upload.width, upload.height}),
                        upload.width < kVramWidth || upload.height < kVramHeight);
  RecordOp op{};
  op[kOpFlags] = static_cast<std::uint32_t>(RecordOpKind::Upload) | (upload.maskCheck ? kOpMaskCheck : 0u) |
                 (upload.maskSet ? kOpMaskSet : 0u);
  op[kOpOriginX] = static_cast<std::uint32_t>(upload.x);
  op[kOpOriginY] = static_cast<std::uint32_t>(upload.y);
  op[kOpSourceX] = static_cast<std::uint32_t>(upload.width);
  op[kOpSourceY] = static_cast<std::uint32_t>(upload.height);
  op[kOpPool] = upload.pixelOffset;
  commit(op, upload.maskCheck);
}

void RecordPlanner::Builder::addCropSeed() {
  for (const RecordCanvas &canvas : canvases_) {
    if (!canvas.crop()) {
      continue;
    }
    const RecordRect &band = canvas.buffer;
    RecordOp op{};
    op[kOpFlags] = static_cast<std::uint32_t>(RecordOpKind::Copy);
    op[kOpOriginX] = static_cast<std::uint32_t>(band.x0);
    op[kOpOriginY] = static_cast<std::uint32_t>(band.y0);
    op[kOpSourceX] = static_cast<std::uint32_t>(band.x0);
    op[kOpSourceY] = static_cast<std::uint32_t>(band.y0);
    WrappedRects rects;
    rects.push_back(band);
    emitCropTransferRects(rects, false);
    commit(op, false);
  }
}

void RecordPlanner::Builder::addReadBack(const present::ReadBackTexture &texture) {
  if (!declares_ || texture.texMode < 0 || texture.texMode > 2) {
    return;
  }
  const RecordRect read{
      texture.readX, texture.readY, texture.readX + texture.readWidth, texture.readY + texture.readHeight};
  for (std::size_t i = 0; i < canvases_.size(); i++) {
    const RecordCanvas &canvas = canvases_[i];
    if (canvas.crop() || read.x1 <= read.x0 || read.y1 <= read.y0 || !containsRect(canvas.buffer, read)) {
      continue;
    }
    RecordRect captured = read;
    captured.x0 -= read.x0 == canvas.buffer.x0 ? canvas.left : 0;
    captured.x1 += read.x1 == canvas.buffer.x1 ? canvas.right : 0;
    commitDeferred();
    // The capture sees every op before it and replaces the one the rest of the record would sample, which samples the
    // new one: a page written after this ends that, for this record only.
    closeBatch();
    target(1 + static_cast<int>(i));
    const PlaneRect capturedPlane = planeRect(captured);
    target(0);
    read_[static_cast<std::size_t>(capturedPlane.plane)].mark(capturedPlane.rect);
    readBack_.reset();
    plan_.capture = RecordCapture{static_cast<std::uint32_t>(plan_.batches.size()), 1 + static_cast<int>(i), captured};
    const int shift = 2 - texture.texMode;
    const RecordRect pageVram{
        texture.pageX, texture.pageY, texture.pageX + texture.pageWidth, texture.pageY + texture.pageHeight};
    declared_ = RecordReadBack{.page = {pageVram.x0 << shift, pageVram.y0, pageVram.x1 << shift, pageVram.y1},
                               .pageVram = pageVram,
                               .texMode = texture.texMode,
                               .read = read,
                               .captured = captured,
                               .weights = static_cast<std::uint32_t>(texture.red) |
                                          (static_cast<std::uint32_t>(texture.green) << 8) |
                                          (static_cast<std::uint32_t>(texture.blue) << 16) |
                                          (static_cast<std::uint32_t>(texture.shift) << 24)};
    // One source a record: a canvas read before this keeps the binding.
    if (plan_.sampledCanvas == 0) {
      readBack_ = declared_;
      canvasReads_ = false;
    }
    return;
  }
}

bool drawAreaSpansBuffer(const present::RecordDrawState &state, const RecordRect &buffer) {
  const Clip area = nativeClip(state);
  return buffer.x0 < buffer.x1 && buffer.y0 < buffer.y1 && area.x0 == buffer.x0 && area.x1 == buffer.x1 - 1 &&
         area.y0 < buffer.y1 && area.y1 >= buffer.y0;
}

bool canvasSurvives(const RecordCanvas &canvas, int displayWidth, int reach) {
  return reach > 0 && canvas.reach == reach && canvas.buffer.x1 - canvas.buffer.x0 == displayWidth;
}

namespace {

// The most rows a display shows of one buffer without interlace.
constexpr int kFieldRows = 256;

} // namespace

bool sameBuffer(const RecordRect &a, const RecordRect &b) {
  const auto within = [](const RecordRect &inner, const RecordRect &outer) {
    return inner.x0 >= outer.x0 && inner.x1 <= outer.x1 && inner.y0 >= outer.y0 && inner.y1 <= outer.y1;
  };
  return within(a, b) || within(b, a);
}

bool canvasHolds(const RecordCanvas &canvas, const RecordRect &display, int reach) {
  const RecordRect &buffer = canvas.buffer;
  return !canvas.crop() && canvas.reach == reach &&
         (buffer == display || (canvas.height() <= kFieldRows && buffer.x0 == display.x0 && buffer.x1 == display.x1 &&
                                buffer.y0 <= display.y0 && buffer.y1 >= display.y1));
}

RecordRect canvasRowsDrawn(const RecordCanvas &canvas, const present::FrameRecord &record) {
  RecordRect rows = canvas.buffer;
  if (canvas.crop()) {
    return rows;
  }
  for (const present::RecordEntry &entry : record.entries()) {
    const auto *primitive = std::get_if<present::DrawPrimitive>(&entry);
    if (primitive == nullptr || !drawAreaSpansBuffer(primitive->state, canvas.buffer)) {
      continue;
    }
    const Clip area = nativeClip(primitive->state);
    const int y0 = std::min(rows.y0, area.y0);
    const int y1 = std::max(rows.y1, area.y1 + 1);
    if (y1 - y0 <= kFieldRows) {
      rows.y0 = y0;
      rows.y1 = y1;
    }
  }
  return rows;
}

RecordCanvas cropCanvas(const RecordRect &display, int p, int q, int unit) {
  const int width = display.x1 - display.x0;
  const int height = display.y1 - display.y0;
  const int rows = height * p / q;
  const int top = display.y0 + (height - rows) / 2;
  RecordCanvas canvas{.buffer = {display.x0, top, display.x1, top + rows},
                      .worldScale = q * unit,
                      .uiScale = p * unit,
                      .uiBuffer = display};
  // The UI's whole display spans the target's height, centred across its width.
  canvas.uiOriginX = display.x0 * canvas.uiScale - (width * canvas.worldScale - width * canvas.uiScale) / 2;
  canvas.uiOriginY = display.y0 * canvas.uiScale;
  return canvas;
}

RecordPlanner::RecordPlanner() : builder_(std::make_unique<Builder>()) {}

RecordPlanner::~RecordPlanner() = default;

void RecordPlanner::setDestinationReadsInPass(bool inPass, bool ordered) {
  builder_->destinationInPass = inPass;
  builder_->destinationOrdered = ordered;
}

void RecordPlanner::setLetteredFonts(std::uint32_t fonts) {
  builder_->letteredFonts = fonts;
}

void RecordPlanner::setReplacements(const present::TextureReplacements *replacements) {
  builder_->replacements = replacements;
}

const RecordRasterPlan &RecordPlanner::plan(const FrameRecord &record,
                                            int scale,
                                            std::span<const RecordCanvas> canvases,
                                            const std::optional<RecordReadBack> &readBack,
                                            bool declares,
                                            const RecordDepth &depth) {
  builder_->begin(std::max(scale, 1), record.clutPool(), record.uploadPixels(), canvases, readBack, declares, depth);
  builder_->moment = record.moment();
  builder_->smooth(record.entries());
  orderEntries(record.entries(), depth.test, order_);
  const auto add = [this, &record](std::size_t index) {
    builder_->entry = index;
    const present::RecordEntry &entry = record.entries()[index];
    if (const auto *primitive = std::get_if<DrawPrimitive>(&entry)) {
      builder_->addPrimitive(*primitive);
    } else if (const auto *fill = std::get_if<present::VramFill>(&entry)) {
      builder_->addFill(*fill);
    } else if (const auto *copy = std::get_if<present::VramCopy>(&entry)) {
      builder_->addCopy(*copy);
    } else if (const auto *upload = std::get_if<present::VramUpload>(&entry)) {
      builder_->addUpload(*upload);
    } else if (const auto *texture = std::get_if<present::ReadBackTexture>(&entry)) {
      builder_->addReadBack(*texture);
    } else if (const auto *shade = std::get_if<present::SkyShade>(&entry)) {
      builder_->addSky(*shade);
    } else if (const auto *scene = std::get_if<present::ShadowSceneRef>(&entry)) {
      builder_->addShadowScene(*scene);
    } else if (const auto *surface = std::get_if<present::SurfaceScene>(&entry)) {
      builder_->addSurfaceScene(*surface);
    } else if (const auto *polygon = std::get_if<present::SurfacePolygon>(&entry)) {
      builder_->addSurfacePolygon(*polygon);
    } else if (const auto *clouds = std::get_if<present::SkyEntry>(&entry)) {
      builder_->addSkyScene(*clouds->scene);
    } else if (const auto *cover = std::get_if<present::CoverScene>(&entry)) {
      builder_->addCoverScene(*cover);
    } else if (const auto *recolour = std::get_if<present::Recolour>(&entry)) {
      builder_->addRecolour(*recolour);
    } else if (const auto *flame = std::get_if<present::FlameShade>(&entry)) {
      builder_->addFlameShade(*flame);
    } else if (const auto *lava = std::get_if<present::LavaShade>(&entry)) {
      builder_->addLavaShade(*lava);
    }
  };
  if (order_.empty()) {
    for (std::size_t index = 0; index < record.entries().size(); ++index) {
      add(index);
    }
  } else {
    for (const std::uint32_t index : order_) {
      add(index);
    }
  }
  return builder_->finish(record.sequence());
}

const RecordRasterPlan &
RecordPlanner::planVramUpload(std::span<const std::uint16_t> vram, int scale, std::span<const RecordCanvas> canvases) {
  builder_->begin(std::max(scale, 1), {}, vram, canvases, std::nullopt, false, RecordDepth{});
  present::VramUpload upload;
  upload.width = kVramWidth;
  upload.height = kVramHeight;
  builder_->addUpload(upload);
  return builder_->finish(0);
}

const RecordRasterPlan &RecordPlanner::planCropSeed(int scale, std::span<const RecordCanvas> canvases) {
  builder_->begin(std::max(scale, 1), {}, {}, canvases, std::nullopt, false, RecordDepth{});
  builder_->addCropSeed();
  return builder_->finish(0);
}

} // namespace psx::gpu
