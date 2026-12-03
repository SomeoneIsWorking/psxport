// record_raster_setup.cpp — gpu.c's polygon, sprite, line and transfer rules, producing RecordPlan work.
#include "record_raster_setup.h"

#include "record_raster_regions.h"
#include "sky_shade_words.h"

#include <lucent/log.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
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

bool skipsRow(const RecordDrawState &state, int nativeY) {
  return state.skipRowParity >= 0 && (nativeY & 1) == state.skipRowParity;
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

// gpu_polygon_sub.c Calc_UVOffsets_Adjust_Verts, in exact integer arithmetic.
void adjustUv(TriVertex vertices[3], int one, bool &offU, bool &offV) {
  const std::int64_t abx = vertices[1].x - vertices[0].x;
  const std::int64_t aby = vertices[1].y - vertices[0].y;
  const std::int64_t bcx = vertices[2].x - vertices[1].x;
  const std::int64_t bcy = vertices[2].y - vertices[1].y;
  const std::int64_t cax = vertices[0].x - vertices[2].x;
  const std::int64_t cay = vertices[0].y - vertices[2].y;
  const std::int64_t dudx = -aby * vertices[2].u - bcy * vertices[0].u - cay * vertices[1].u;
  const std::int64_t dvdx = -aby * vertices[2].v - bcy * vertices[0].v - cay * vertices[1].v;
  const std::int64_t dudy = abx * vertices[2].u + bcx * vertices[0].u + cax * vertices[1].u;
  const std::int64_t dvdy = abx * vertices[2].v + bcx * vertices[0].v + cax * vertices[1].v;
  const std::int64_t area = bcx * cay - bcy * cax;
  const std::int64_t texArea =
      static_cast<std::int64_t>(vertices[1].u - vertices[0].u) * (vertices[2].v - vertices[0].v) -
      static_cast<std::int64_t>(vertices[2].u - vertices[0].u) * (vertices[1].v - vertices[0].v);
  if (area == 0 || texArea == 0) {
    return;
  }
  const std::int64_t sign = area > 0 ? 1 : -1;
  const bool negDudx = dudx * sign < 0;
  const bool negDudy = dudy * sign < 0;
  const bool negDvdx = dvdx * sign < 0;
  const bool negDvdy = dvdy * sign < 0;
  const bool zeroDudx = dudx == 0;
  const bool zeroDudy = dudy == 0;
  const bool zeroDvdx = dvdx == 0;
  const bool zeroDvdy = dvdy == 0;
  if ((negDudx && zeroDudy) || (negDudy && zeroDudx)) {
    offU = true;
  }
  if ((negDvdx && zeroDvdy) || (negDvdy && zeroDvdx)) {
    offV = true;
  }
  // gpu.c's Wild Arms 2 sprite fix.
  const bool hasOne = aby == one || bcy == one || cay == one;
  const bool hasZero = aby == 0 || bcy == 0 || cay == 0;
  const bool hasMinusOne = aby == -one || bcy == -one || cay == -one;
  if (zeroDvdx && hasOne && hasZero && hasMinusOne && negDvdy) {
    if (aby == -one) {
      vertices[0].v = vertices[1].v - 1;
    } else if (bcy == -one) {
      vertices[1].v = vertices[2].v - 1;
    } else if (cay == -one) {
      vertices[2].v = vertices[0].v - 1;
    }
    if (aby == one) {
      vertices[1].v = vertices[0].v - 1;
    } else if (bcy == one) {
      vertices[2].v = vertices[1].v - 1;
    } else if (cay == one) {
      vertices[0].v = vertices[2].v - 1;
    }
  }
}

// Target pixels a vertex's place lies past its whole pixel, truncated as the GTE truncates; native scale keeps the
// guest's pixel.
std::int32_t placeOffset(float sub, int scale) {
  return scale == 1 ? 0 : static_cast<std::int32_t>(std::floor(sub * static_cast<float>(scale)));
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
                   vertex.b};
}

constexpr std::uint64_t makePolyXFP(std::int32_t x) {
  return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32) + ((1ull << 32) - (1ull << 11));
}

std::int64_t makePolyXFPStep(std::int32_t dx, std::int32_t dy) {
  std::int64_t dxEx = static_cast<std::int64_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(dx)) << 32);
  if (dxEx < 0) {
    dxEx -= dy - 1;
  }
  if (dxEx > 0) {
    dxEx += dy - 1;
  }
  return dxEx / dy;
}

std::int32_t polyXInt(std::uint64_t xfp) {
  return static_cast<std::int32_t>(static_cast<std::int64_t>(xfp) >> 32);
}

std::int64_t lineDivide(std::int64_t delta, std::int32_t dk) {
  delta = static_cast<std::int64_t>(static_cast<std::uint64_t>(delta) << 32);
  if (delta < 0) {
    delta -= dk - 1;
  }
  if (delta > 0) {
    delta += dk - 1;
  }
  return delta / dk;
}

// One part of a triangle's edge walk (rows A..B or B..C), in VRAM-space scaled pixels. gpu.c plots
// interpolant row r at row r + rowShift and covers [wrapped left, wrapped left + right - left) there.
struct TrianglePart {
  std::int32_t rowShift = 0;
  std::uint64_t edge[2] = {}; // left, right x at interpolant row 0
  std::uint64_t step[2] = {};
  int rowLow = 0; // plotted rows, half open
  int rowHigh = 0;
  std::int64_t half = 0; // the 11-bit x wrap at the walk's scale
};

// Plotted columns [x0, x1), and how far wrapping moved them from the interpolant columns.
struct PlottedSpan {
  int x0 = 0;
  int x1 = 0;
  std::int64_t shift = 0;
};

PlottedSpan plottedSpan(const TrianglePart &part, int row) {
  const auto yi = static_cast<std::uint64_t>(static_cast<std::int64_t>(row - part.rowShift));
  const std::int32_t left = polyXInt(part.edge[0] + yi * part.step[0]);
  const std::int32_t right = polyXInt(part.edge[1] + yi * part.step[1]);
  const auto x0 = static_cast<int>(wrapSigned(left, part.half));
  return {x0, x0 + (right - left), x0 - static_cast<std::int64_t>(left)};
}

// `area` narrowed to the columns any of its rows covers. Each edge is linear in the row. A canvas also covers the
// unwrapped columns, which lie past VRAM's.
RecordRect coveredColumns(const TrianglePart &part, RecordRect area, bool canvas) {
  const PlottedSpan a = plottedSpan(part, area.y0);
  const PlottedSpan b = area.y1 - 1 == area.y0 ? a : plottedSpan(part, area.y1 - 1);
  if (a.shift == b.shift) {
    std::int64_t x0 = std::min(a.x0, b.x0);
    std::int64_t x1 = std::max(a.x1, b.x1);
    if (canvas) {
      x0 = std::min(x0, x0 - a.shift);
      x1 = std::max(x1, x1 - a.shift);
    }
    area.x0 = static_cast<int>(std::max<std::int64_t>(x0, area.x0));
    area.x1 = static_cast<int>(std::min<std::int64_t>(x1, area.x1));
  }
  return area;
}

std::int64_t calcis(const TriVertex vertices[3], std::int32_t TriVertex::*x, std::int32_t TriVertex::*y) {
  const TriVertex &A = vertices[0];
  const TriVertex &B = vertices[1];
  const TriVertex &C = vertices[2];
  return static_cast<std::int64_t>(B.*x - A.*x) * (C.*y - B.*y) -
         static_cast<std::int64_t>(C.*x - B.*x) * (B.*y - A.*y);
}

// gpu_polygon.c DrawTriangle's vertex order and edge walk, in VRAM-space pixels at `s`.
struct TriangleWalk {
  TriVertex vertices[3]; // sorted by y
  unsigned core = 0;
  std::int64_t denom = 0;
  TrianglePart parts[2];
};

// gpu.c skips a polygon with an edge as long as VRAM in either axis.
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

// gpu.c's vertex order, core vertex and area, or nothing when it draws no triangle; the edge parts are left to
// walkEdges, which only the native walk needs.
std::optional<TriangleWalk> sortTriangle(const TriVertex input[3], int s) {
  if (!withinVramSpan(input, s)) {
    return std::nullopt;
  }
  TriangleWalk walk;
  TriVertex *vertices = walk.vertices;
  std::copy(input, input + 3, vertices);
  unsigned cvtemp = 0;
  if (vertices[1].x <= vertices[0].x) {
    cvtemp = vertices[2].x <= vertices[1].x ? (1u << 2) : (1u << 1);
  } else if (vertices[2].x < vertices[0].x) {
    cvtemp = 1u << 2;
  } else {
    cvtemp = 1u << 0;
  }
  if (vertices[2].y < vertices[1].y) {
    std::swap(vertices[2], vertices[1]);
    cvtemp = ((cvtemp >> 1) & 0x2) | ((cvtemp << 1) & 0x4) | (cvtemp & 0x1);
  }
  if (vertices[1].y < vertices[0].y) {
    std::swap(vertices[1], vertices[0]);
    cvtemp = ((cvtemp >> 1) & 0x1) | ((cvtemp << 1) & 0x2) | (cvtemp & 0x4);
  }
  if (vertices[2].y < vertices[1].y) {
    std::swap(vertices[2], vertices[1]);
    cvtemp = ((cvtemp >> 1) & 0x2) | ((cvtemp << 1) & 0x4) | (cvtemp & 0x1);
  }
  walk.core = cvtemp >> 1;
  if (vertices[0].y == vertices[2].y) {
    return std::nullopt;
  }
  walk.denom = calcis(vertices, &TriVertex::x, &TriVertex::y);
  if (walk.denom == 0) {
    return std::nullopt;
  }
  return walk;
}

void walkEdges(TriangleWalk &walk, int s) {
  const TriVertex *vertices = walk.vertices;
  const std::uint64_t baseCoord = makePolyXFP(vertices[0].x);
  const std::int64_t baseStep = makePolyXFPStep(vertices[2].x - vertices[0].x, vertices[2].y - vertices[0].y);
  std::int64_t boundUpper = 0;
  bool rightFacing = false;
  if (vertices[1].y == vertices[0].y) {
    rightFacing = vertices[1].x > vertices[0].x;
  } else {
    boundUpper = makePolyXFPStep(vertices[1].x - vertices[0].x, vertices[1].y - vertices[0].y);
    rightFacing = boundUpper > baseStep;
  }
  const std::int64_t boundLower = vertices[2].y == vertices[1].y
                                      ? 0
                                      : makePolyXFPStep(vertices[2].x - vertices[1].x, vertices[2].y - vertices[1].y);
  const unsigned vo = walk.core != 0 ? 1u : 0u;
  const unsigned vp = walk.core == 2 ? 3u : 0u;
  struct Tripart {
    std::uint64_t coord[2] = {};
    std::uint64_t step[2] = {};
    std::int32_t yCoord = 0;
    std::int32_t yBound = 0;
    bool decrement = false;
  } tripart[2];
  const auto along = [&](std::int32_t y) {
    return baseCoord + static_cast<std::uint64_t>(static_cast<std::int64_t>(y - vertices[0].y) * baseStep);
  };
  const int r = rightFacing ? 1 : 0;
  {
    Tripart &part = tripart[vo];
    part.yCoord = vertices[0 ^ vo].y;
    part.yBound = vertices[1 ^ vo].y;
    part.coord[r] = makePolyXFP(vertices[0 ^ vo].x);
    part.step[r] = static_cast<std::uint64_t>(boundUpper);
    part.coord[1 - r] = along(vertices[vo].y);
    part.step[1 - r] = static_cast<std::uint64_t>(baseStep);
    part.decrement = vo != 0;
  }
  {
    Tripart &part = tripart[vo ^ 1];
    part.yCoord = vertices[1 ^ vp].y;
    part.yBound = vertices[2 ^ vp].y;
    part.coord[r] = makePolyXFP(vertices[1 ^ vp].x);
    part.step[r] = static_cast<std::uint64_t>(boundLower);
    part.coord[1 - r] = along(vertices[1 ^ vp].y);
    part.step[1 - r] = static_cast<std::uint64_t>(baseStep);
    part.decrement = vp != 0;
  }

  // gpu.c plots 11-bit rows: a part stops at the clip, before its rows could wrap, so one shift serves it.
  const std::int64_t half = static_cast<std::int64_t>(kVramWidth) * s;
  for (int i = 0; i < 2; i++) {
    const Tripart &rows = tripart[i];
    TrianglePart &part = walk.parts[i];
    const std::int32_t first = rows.decrement ? rows.yCoord - 1 : rows.yCoord;
    const std::int32_t count = rows.decrement ? rows.yCoord - rows.yBound : rows.yBound - rows.yCoord;
    part.half = half;
    part.rowShift = static_cast<std::int32_t>(wrapSigned(first, half) - first);
    part.rowLow = (rows.decrement ? rows.yBound : rows.yCoord) + part.rowShift;
    part.rowHigh = part.rowLow + std::max(count, 0);
    for (int side = 0; side < 2; side++) {
      part.step[side] = rows.step[side];
      part.edge[side] =
          rows.coord[side] - static_cast<std::uint64_t>(static_cast<std::int64_t>(rows.yCoord)) * rows.step[side];
    }
  }
}

// A triangle's colour or texel interpolant as a plane over VRAM-space target coordinates, in channel units. At the
// pixel centre (x + 0.5, y + 0.5) it is gpu.c's value at pixel (x, y), which the hardware's interpolation then gives.
struct Interpolant {
  double at = 0.0; // the value at (0, 0)
  double dx = 0.0;
  double dy = 0.0;

  double operator()(double x, double y) const {
    return at + dx * x + dy * y;
  }
};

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
  // Most triangles lie inside their clip, and cutting one there keeps its corners as they are.
  if (std::all_of(polygon.begin(), polygon.begin() + count, [&](const ClipPoint &p) {
        return p.x >= x0 && p.x <= x1 && p.y >= y0 && p.y <= y1;
      })) {
    return count >= 3 ? count : 0;
  }
  // Most others lie wholly past one side, which leaves nothing.
  const auto allPast = [&](auto past) {
    return std::all_of(polygon.begin(), polygon.begin() + count, past);
  };
  if (allPast([&](const ClipPoint &p) {
        return p.x < x0;
      }) ||
      allPast([&](const ClipPoint &p) {
        return p.x > x1;
      }) ||
      allPast([&](const ClipPoint &p) {
        return p.y < y0;
      }) ||
      allPast([&](const ClipPoint &p) {
        return p.y > y1;
      })) {
    return 0;
  }
  const double bounds[4] = {x0, x1, y0, y1};
  for (int side = 0; side < 4 && count >= 3; side++) {
    const double bound = bounds[side];
    const bool vertical = side < 2;
    const bool low = (side & 1) == 0;
    const auto inside = [&](const ClipPoint &p) {
      const double at = vertical ? p.x : p.y;
      return low ? at >= bound : at <= bound;
    };
    ClipPolygon cut{};
    int kept = 0;
    for (int i = 0; i < count; i++) {
      const ClipPoint &a = polygon[static_cast<std::size_t>(i)];
      const ClipPoint &b = polygon[static_cast<std::size_t>((i + 1) % count)];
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
    polygon = cut;
    count = kept;
  }
  return count >= 3 ? count : 0;
}

// A colour interpolant as a RecordShape stores it.
std::uint32_t colourBits(double value) {
  const double bits = std::round((value - kColourFloor) * kColourStep);
  return static_cast<std::uint32_t>(std::clamp(bits, 0.0, 65535.0));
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

// The triangle's 1/depth as a plane over native VRAM coordinates, from its first vertex: 1/z is linear on screen. The
// depth it leaves lies back by the mark's bin and by what its draw site sorts it back.
RecordOp depthPlane(const DrawPrimitive &primitive, int firstVertex, const present::DepthMark &mark) {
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
  const double det = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
  double a = 0.0;
  double b = 0.0;
  // A triangle with no area on screen covers nothing its plane could order.
  if (std::abs(det) > 1e-9) {
    a = ((w[1] - w[0]) * (y[2] - y[0]) - (w[2] - w[0]) * (y[1] - y[0])) / det;
    b = ((x[1] - x[0]) * (w[2] - w[0]) - (x[2] - x[0]) * (w[1] - w[0])) / det;
  }
  const float plane[] = {static_cast<float>(w[0]),
                         static_cast<float>(a),
                         static_cast<float>(b),
                         static_cast<float>(x[0]),
                         static_cast<float>(y[0]),
                         mark.bin + back};
  RecordOp op{};
  op[kOpFlags] = static_cast<std::uint32_t>(RecordOpKind::DepthPlane);
  std::memcpy(&op[kDepthInverse], plane, sizeof plane);
  op[kDepthNearer] = std::bit_cast<std::uint32_t>(primitive.vertices[static_cast<std::size_t>(firstVertex)].nearer);
  return op;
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
    shadows_ = depth.shadows;
    plan_.shadow.reset();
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
    for (WrittenMap &plane : synced_) {
      plane.clear();
    }
    for (ReadMap &plane : read_) {
      plane.clear();
    }
    plan_.clutPool = clutPool;
    plan_.uploadPool = uploadPool;
    canvases_ = canvases;
    crops_ = std::ranges::any_of(canvases, [](const RecordCanvas &canvas) {
      return canvas.crop();
    });
    batchStart_ = {};
    for (RectRegion &reads : batchReads_) {
      reads.clear();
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
  // The next `shade.polygons` polygons draw as Sky ops.
  void addSky(const present::SkyShade &shade) {
    sky_ = shade;
    skyPolygons_ = shade.polygons;
  }
  // The depth-tested triangles after this shade against the scene `scene` names, when it is still kept.
  void addShadowScene(const present::ShadowSceneRef &scene) {
    if (depthTest_ == nullptr || shadows_ == nullptr) {
      return;
    }
    plan_.shadow = shadows_->find(scene.id);
    plan_.shadowView = scene.view;
  }

  // `sequence` is the planned record's, 0 for a VRAM upload.
  const RecordRasterPlan &finish(std::uint64_t sequence) {
    closeBatch();
    plan_.readBack = declared_ ? declared_ : readBack_;
    std::size_t shapes = 0;
    for (const std::vector<RecordShape> &plane : plan_.shapes) {
      shapes += plane.size();
    }
    lucent::debug("record_plan",
                  "record {} scale {}: {} ops, {} shapes, {} batches, {} depth groups, {} lines",
                  sequence,
                  plan_.scale,
                  plan_.ops.size(),
                  shapes,
                  plan_.batches.size(),
                  depthGroups_,
                  lines_);
    return plan_;
  }

private:
  struct TriangleSetup {
    std::uint32_t base[5] = {};
    std::uint32_t dx[5] = {};
    std::uint32_t dy[5] = {};
  };
  struct PlaneShape {
    int plane = 0;
    RecordShape quad;
  };
  struct PlaneRect {
    int plane = 0;
    RecordRect rect; // native pixels of the plane
  };

  void addPolygon(const DrawPrimitive &primitive);
  // `scaled` at the plan scale draws; `native`, the same vertices at 1x, decides what the op writes.
  void addTriangle(const TriVertex scaled[3],
                   const TriVertex native[3],
                   const DrawPrimitive &primitive,
                   int firstVertex,
                   bool offU,
                   bool offV);
  void addSprite(const DrawPrimitive &primitive);
  void addLine(const DrawPrimitive &primitive);
  // A flat rectangle spanning the buffer's columns fills the margins; a read-back one continues past either edge.
  void addCanvasMargins(const DrawPrimitive &primitive);
  // How `primitive` samples readBack_, or else a displayed buffer's canvas, when it does (RecordReadBack).
  std::optional<ReadBackShift> readBackShift(const DrawPrimitive &primitive) const;

  PlaneClips planeClips(const RecordDrawState &state) const;
  void target(int plane);
  RecordOp primitiveOp(const DrawPrimitive &primitive, RecordOpKind kind) const;
  // A Sky op of sky_ for `primitive`: every row, opaque, its centre moved by the draw offset.
  RecordOp skyOp(const DrawPrimitive &primitive) const;
  void textureReads(const RecordDrawState &state, const TexelRange &u, const TexelRange &v);
  // A rect in VRAM-space scaled pixels placed on the current target plane, its pixels marked written separately.
  void place(RecordShape quad);
  // A triangle through `corners` (VRAM-space scaled pixels, moved by `shiftX`/`shiftY` from where its interpolants
  // lie) placed on the current target plane; returns its bounds there.
  // A depth-tested one carries its DepthPlane `depth`'s 1/z at each corner, and under perspective_ texels
  // perspective-correct across `triangle`, the unclipped triangle `corners` cut from.
  RecordRect placeTriangle(const ClipPoint *corners,
                           const ClipPoint *triangle,
                           const Interpolant *planes,
                           double shiftX,
                           double shiftY,
                           std::uint32_t texels,
                           const RecordOp *depth);
  // `rect`, VRAM-space native pixels, in the current target plane's written-map pixels.
  PlaneRect planeRect(const RecordRect &rect) const;
  // VRAM-space native pixels the op writes on the current target plane.
  void markWritten(const RecordRect &rect);
  // One row's columns of markWritten, `covered` a row tall.
  void markWrittenRow(const RecordRect &covered);
  // VRAM-space native pixels a sliver's triangles reach on the current target plane, which it does not write at 1x.
  void markReached(const RecordRect &rect);
  // A VRAM-space native rect drawn and written on the current target plane.
  void emit(const RecordRect &rect, std::uint32_t param = 0);
  // A VRAM-space scaled quad drawn on the current target plane, `written` its native footprint.
  void emit(const RecordRect &written, const RecordShape &quad);
  // VRAM rects written by a transfer, into VRAM and where they land in each canvas buffer.
  void emitTransferRects(const WrappedRects &rects);
  // A copy placed past its whole pixels, as emitTransferRects for one rect: `quad` scaled, `written` its footprint.
  void emitPlacedTransfer(const RecordRect &written, const RecordShape &quad);
  // Keeps the op when its native footprint reached a plane, whatever its shapes at this scale.
  // `plane`, when given, is pushed right after `op`: its DepthPlane.
  void commit(const RecordOp &op, bool readsDestination, const RecordOp *plane = nullptr);
  // Marks what the op reads in read_ and, for an opaque fill, adds what it writes unread to plan_.overwritten.
  void noteReads(const RecordOp &op, bool readsDestination);
  // The depth group parity of a tested polygon writing opWrites_ and reaching opReaches_: a new group when it covers a
  // pixel the open one does.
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
  std::array<WrittenMap, kRecordPlanes> synced_; // pixels written since the plane's last sync (unordered in-pass reads)
  std::array<WrittenMap, kRecordPlanes> grouped_;    // pixels the open depth group's polygons cover
  std::array<ReadMap, kRecordPlanes> read_;          // pixels the record read so far (RecordRasterPlan::overwritten)
  std::array<RectRegion, kRecordPlanes> batchReads_; // RecordPlaneBatch::reads of the open batch
  std::uint32_t groupParity_ = 0;
  bool groupOpen_ = false;
  int depthGroups_ = 0;
  std::vector<std::uint32_t> models_; // the record's Model models, by first appearance
  std::array<std::uint32_t, kRecordPlanes> batchStart_{};
  std::vector<PlaneShape> opShapes_;
  AreaList opWrites_;
  AreaList opReaches_; // a sliver's: its depth group counts them, its batch does not
  std::vector<RecordRect> opReads_;
  std::vector<PlaneRect> opPlaneReads_; // the planned primitive's canvas reads, for each op it commits
  bool reaches_ = false;
  int lines_ = 0; // line primitives planned

public:
  bool destinationInPass = false; // RecordPlanner::setDestinationReadsInPass
  bool destinationOrdered = false;
  std::uint32_t letteredFonts = 0;                            // RecordPlanner::setLetteredFonts
  const present::TextureReplacements *replacements = nullptr; // RecordPlanner::setReplacements

private:
  std::optional<RecordReadBack> readBack_; // what primitives sample
  std::optional<RecordReadBack> declared_; // this record's declaration, from the next record on
  bool declares_ = false;
  const present::DepthTest *depthTest_ = nullptr; // null: every primitive in slot order
  const present::ShadowScenes *shadows_ = nullptr;
  bool perspective_ = false;             // depth-tested triangles' texels perspective-correct
  std::optional<present::SkyShade> sky_; // the shade the next skyPolygons_ polygons take
  std::uint32_t skyPolygons_ = 0;
  std::optional<ReadBackShift> sampling_; // the primitive being planned's
  bool canvasReads_ = false;              // no capture was held when the record began, so none of its ops samples one
};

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

RecordOp RecordPlanner::Builder::primitiveOp(const DrawPrimitive &primitive, RecordOpKind kind) const {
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
  // A crop canvas shows the record's picture whole; the field weave stays in the image.
  if (state.skipRowParity >= 0 && pass_ == Pass::Main) {
    flags |= kOpSkipRows | (state.skipRowParity != 0 ? kOpSkipParity : 0u);
  }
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
            replacements->find(primitive, plan_.clutPool)) {
      op[kOpFlags] |= kOpReplace;
      op[kOpReplaceTexel] = halves(stamp->texelX, stamp->texelY);
      op[kOpReplaceAtlas] = halves(stamp->atlasX, stamp->atlasY);
      op[kOpReplaceSize] = halves(stamp->width, stamp->height);
      op[kOpReplaceScale] = static_cast<std::uint32_t>(stamp->scale) |
                            (stamp->indexed ? static_cast<std::uint32_t>(kOpReplaceIndexed) : 0u);
    }
  }
  // gpu.c RecalcTexWindowStuff.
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
  if (primitive.kind == PrimitiveKind::Sprite) {
    if (primitive.flipX || primitive.flipY) {
      return std::nullopt;
    }
    pixels.x1 = first.x + primitive.width;
    pixels.y1 = first.y + primitive.height;
  } else if (primitive.kind == PrimitiveKind::Polygon) {
    for (int i = 0; i < primitive.vertexCount; i++) {
      const present::RecordVertex &vertex = primitive.vertices[static_cast<std::size_t>(i)];
      if (vertex.subX != 0.0f || vertex.subY != 0.0f || vertex.u - vertex.x != du || vertex.v - vertex.y != dv) {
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
  if (!containsRect(readBack.page, texels)) {
    return std::nullopt;
  }
  const ReadBackShift shift{.x = uAdd + du - readBack.page.x0 + readBack.read.x0,
                            .y = state.texPageY + dv - readBack.page.y0 + readBack.read.y0,
                            .captured = readBack.captured,
                            .weights = readBack.weights,
                            .originX = readBack.captured.x0,
                            .originY = readBack.captured.y0};
  if (!containsRect(readBack.captured,
                    {pixels.x0 + shift.x, pixels.y0 + shift.y, pixels.x1 + shift.x, pixels.y1 + shift.y})) {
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

void RecordPlanner::Builder::place(RecordShape quad) {
  quad.x0 -= scaledOriginX_;
  quad.y0 -= scaledOriginY_;
  quad.x1 -= scaledOriginX_;
  quad.y1 -= scaledOriginY_;
  quad.mapping = mapping_;
  opShapes_.push_back(PlaneShape{plane_, quad});
}

RecordRect RecordPlanner::Builder::placeTriangle(const ClipPoint *corners,
                                                 const ClipPoint *triangle,
                                                 const Interpolant *planes,
                                                 double shiftX,
                                                 double shiftY,
                                                 std::uint32_t texels,
                                                 const RecordOp *depth) {
  RecordShape shape{.mapping = mapping_, .kind = kShapeTriangle, .texels = texels};
  float field[kDepthModel] = {};
  if (depth != nullptr) {
    std::memcpy(&field[kDepthInverse], &(*depth)[kDepthInverse], sizeof(float) * (kDepthModel - kDepthInverse));
  }
  const double s = scale_;
  // The plane lies over the plotted native pixels, as the depth the guest's draw left there.
  const auto inverseDepth = [&](double x, double y) {
    return field[kDepthInverse] + field[kDepthSlopeX] * (x / s - field[kDepthOriginX]) +
           field[kDepthSlopeY] * (y / s - field[kDepthOriginY]);
  };
  // Under perspective_, each corner's texel is the triangle's vertices' texels weighted by their 1/z.
  std::array<double, 3> vertexDepth{};
  std::array<std::array<double, 2>, 3> vertexTexel{};
  const double area = (triangle[1].x - triangle[0].x) * (triangle[2].y - triangle[0].y) -
                      (triangle[2].x - triangle[0].x) * (triangle[1].y - triangle[0].y);
  bool perspective = perspective_ && depth != nullptr && std::abs(area) > 1e-9;
  for (std::size_t v = 0; perspective && v < 3; v++) {
    vertexDepth.at(v) = inverseDepth(triangle[v].x, triangle[v].y);
    vertexTexel.at(v) = {planes[3](triangle[v].x - shiftX, triangle[v].y - shiftY),
                         planes[4](triangle[v].x - shiftX, triangle[v].y - shiftY)};
    perspective = vertexDepth.at(v) > 0.0;
  }
  shape.perspective = perspective ? 1u : 0u;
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
    // Interpolants lie where gpu.c's walk puts them, before an 11-bit wrap moved the plotted pixels.
    const double ix = x - shiftX;
    const double iy = y - shiftY;
    double u = planes[3](ix, iy);
    double v = planes[4](ix, iy);
    if (perspective) {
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
      }
      u = uw / w;
      v = vw / w;
    }
    shape.corners.at(k) = {static_cast<float>(x - scaledOriginX_),
                           static_cast<float>(y - scaledOriginY_),
                           static_cast<float>(u),
                           static_cast<float>(v)};
    shape.colours.at(k) = {colourBits(planes[0](ix, iy)) | (colourBits(planes[1](ix, iy)) << 16),
                           colourBits(planes[2](ix, iy))};
    shape.depths.at(k) = static_cast<float>(inverseDepth(x, y));
  }
  if (depth != nullptr) {
    shape.depths.at(3) = std::bit_cast<float>((*depth)[kDepthNearer]);
  }
  const RecordRect bounds{static_cast<int>(std::floor(x0)),
                          static_cast<int>(std::floor(y0)),
                          static_cast<int>(std::ceil(x1)),
                          static_cast<int>(std::ceil(y1))};
  shape.x0 = bounds.x0 - scaledOriginX_;
  shape.y0 = bounds.y0 - scaledOriginY_;
  shape.x1 = bounds.x1 - scaledOriginX_;
  shape.y1 = bounds.y1 - scaledOriginY_;
  opShapes_.push_back(PlaneShape{plane_, shape});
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
  const PlaneRect mapped = planeRect(rect);
  opWrites_.rect(mapped.plane, mapped.rect);
}

void RecordPlanner::Builder::markWrittenRow(const RecordRect &covered) {
  if (mapping_ == kMappingCropUi) {
    markWritten(covered);
    return;
  }
  opWrites_.row(plane_, covered.y0 - originY_, {covered.x0 - originX_, covered.x1 - originX_});
}

void RecordPlanner::Builder::markReached(const RecordRect &rect) {
  const PlaneRect mapped = planeRect(rect);
  opReaches_.rect(mapped.plane, mapped.rect);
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

void RecordPlanner::Builder::commit(const RecordOp &op, bool readsDestination, const RecordOp *plane) {
  if (!reaches_) {
    opShapes_.clear();
    opWrites_.clear();
    opReaches_.clear();
    opReads_.clear();
    return;
  }
  reaches_ = false;
  bool conflict = false;
  for (const RecordRect &read : opReads_) {
    conflict = conflict || written_[0].any(read);
  }
  for (const PlaneRect &read : opPlaneReads_) {
    conflict = conflict || written_[static_cast<std::size_t>(read.plane)].any(read.rect);
  }
  if (readsDestination && !destinationInPass) {
    for (std::size_t i = 0; i < opWrites_.size() && !conflict; i++) {
      const AreaList::Entry write = opWrites_[i];
      conflict = written_[static_cast<std::size_t>(write.plane)].any(write.area);
    }
  }
  if (conflict) {
    closeBatch();
  }
  if (readsDestination && destinationInPass && !destinationOrdered) {
    for (std::size_t i = 0; i < opWrites_.size(); i++) {
      const AreaList::Entry write = opWrites_[i];
      const auto plane = static_cast<std::size_t>(write.plane);
      if (synced_[plane].any(write.area)) {
        plan_.syncs[plane].push_back(static_cast<std::uint32_t>(plan_.shapes[plane].size()));
        synced_[plane].clear();
      }
    }
  }
  noteReads(op, readsDestination);
  const auto opIndex = static_cast<std::uint32_t>(plan_.ops.size());
  plan_.ops.push_back(op);
  if ((op[kOpFlags] & (kOpDepthTest | kOpDepthObject | kOpDepthModel)) == kOpDepthTest) {
    plan_.ops.back()[kOpFlags] |= depthGroup();
  }
  if (plane != nullptr) {
    plan_.ops.push_back(*plane);
  }
  for (PlaneShape &pending : opShapes_) {
    pending.quad.op = opIndex;
    plan_.shapes[static_cast<std::size_t>(pending.plane)].push_back(pending.quad);
    const RecordShape &quad = pending.quad;
    // A plane's pixels per native pixel of its written map.
    const int s =
        cropPlane(pending.plane) ? canvases_[static_cast<std::size_t>(pending.plane - 1)].worldScale : plan_.scale;
    written_[static_cast<std::size_t>(pending.plane)].extend(
        {quad.x0 / s, quad.y0 / s, (quad.x1 + s - 1) / s, (quad.y1 + s - 1) / s});
  }
  for (std::size_t i = 0; i < opWrites_.size(); i++) {
    const AreaList::Entry write = opWrites_[i];
    written_[static_cast<std::size_t>(write.plane)].mark(write.area);
    if (destinationInPass && !destinationOrdered) {
      synced_[static_cast<std::size_t>(write.plane)].mark(write.area);
    }
  }
  for (const AreaList *areas : {&opWrites_, &opReaches_}) {
    for (std::size_t i = 0; i < areas->size() && readBack_; i++) {
      const AreaList::Entry write = (*areas)[i];
      if (write.plane != 0 || !rectsOverlap(write.area.bounds, readBack_->pageVram)) {
        continue;
      }
      forEachRect(write.area, [&](const RecordRect &rect) {
        if (readBack_ && rectsOverlap(rect, readBack_->pageVram)) {
          readBack_.reset();
        }
      });
    }
  }
  opShapes_.clear();
  opWrites_.clear();
  opReaches_.clear();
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
    for (const AreaList *areas : {&opWrites_, &opReaches_}) {
      for (std::size_t i = 0; i < areas->size(); i++) {
        const AreaList::Entry write = (*areas)[i];
        const auto plane = static_cast<std::size_t>(write.plane);
        forEachRect(write.area, [&](const RecordRect &rect) {
          read_[plane].mark(rect);
          if (!destinationInPass) {
            batchReads_[plane].add(rect);
          }
        });
      }
    }
  }
  // A fill that skips rows leaves the others as they were.
  if (op[kOpFlags] != static_cast<std::uint32_t>(RecordOpKind::Fill)) {
    return;
  }
  for (std::size_t i = 0; i < opWrites_.size(); i++) {
    const AreaList::Entry write = opWrites_[i];
    if (cropPlane(write.plane)) {
      continue;
    }
    const auto plane = static_cast<std::size_t>(write.plane);
    forEachRect(write.area, [&](const RecordRect &rect) {
      if (!read_[plane].any(rect)) {
        plan_.overwritten[plane].push_back(rect);
      }
    });
  }
}

std::uint32_t RecordPlanner::Builder::depthGroup() {
  bool covered = false;
  for (const AreaList *areas : {&opWrites_, &opReaches_}) {
    for (std::size_t i = 0; i < areas->size() && !covered; i++) {
      const AreaList::Entry write = (*areas)[i];
      covered = grouped_[static_cast<std::size_t>(write.plane)].any(write.area);
    }
  }
  if (covered) {
    closeDepthGroup();
  }
  if (!groupOpen_) {
    groupOpen_ = true;
    depthGroups_++;
  }
  for (const AreaList *areas : {&opWrites_, &opReaches_}) {
    for (std::size_t i = 0; i < areas->size(); i++) {
      const AreaList::Entry write = (*areas)[i];
      grouped_[static_cast<std::size_t>(write.plane)].mark(write.area);
    }
  }
  return groupParity_;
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
  for (WrittenMap &plane : grouped_) {
    plane.clear();
  }
  groupParity_ ^= kOpDepthGroup;
  groupOpen_ = false;
}

void RecordPlanner::Builder::closeBatch() {
  closeDepthGroup();
  RecordBatch batch;
  bool any = false;
  for (std::size_t plane = 0; plane < kRecordPlanes; plane++) {
    const auto end = static_cast<std::uint32_t>(plan_.shapes[plane].size());
    batch.planes[plane] = RecordPlaneBatch{
        batchStart_[plane], end, written_[plane].empty() ? RecordRect{} : written_[plane].bounds(), batchReads_[plane]};
    any = any || end > batchStart_[plane];
    batchStart_[plane] = end;
    written_[plane].clear();
    synced_[plane].clear();
    batchReads_[plane].clear();
  }
  if (any) {
    plan_.batches.push_back(batch);
  }
}

void RecordPlanner::Builder::addPrimitive(const DrawPrimitive &primitive) {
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
  if (skyPolygons_ > 0 && primitive.kind == PrimitiveKind::Polygon) {
    --skyPolygons_;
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
  for (std::size_t i = 0; i < 4; i++) {
    scaled[i] = scaledVertex(primitive.vertices[i], s);
    native[i] = scaledVertex(primitive.vertices[i], 1);
  }
  TriVertex first[3] = {scaled[0], scaled[1], scaled[2]};
  // The second triangle starts from the first's vertices before the UV adjustment.
  TriVertex second[3] = {scaled[1], scaled[2], scaled[3]};
  bool offU = false;
  bool offV = false;
  if (primitive.textured) {
    adjustUv(first, s, offU, offV);
  }
  addTriangle(first, native, primitive, 0, offU, offV);
  if (primitive.vertexCount == 4) {
    if (primitive.textured) {
      adjustUv(second, s, offU, offV);
    }
    addTriangle(second, native + 1, primitive, 1, offU, offV);
  }
}

void RecordPlanner::Builder::addTriangle(const TriVertex scaled[3],
                                         const TriVertex native[3],
                                         const DrawPrimitive &primitive,
                                         int firstVertex,
                                         bool offU,
                                         bool offV) {
  const int s = scale_;
  const std::optional<TriangleWalk> walk = sortTriangle(scaled, s);
  if (!walk || !withinVramSpan(native, 1)) {
    return;
  }
  // The native walk decides what the op writes, so ops and batches are the same at every scale. A triangle whose
  // places give it area where its words give none (a sliver a clip cut) writes no native pixel, as at 1x, but its
  // triangles reach native pixels its neighbours cover, which only its depth group counts.
  std::optional<TriangleWalk> nativeWalk = s == 1 ? walk : sortTriangle(native, 1);
  if (nativeWalk) {
    walkEdges(*nativeWalk, 1);
  }
  const TriVertex *vertices = walk->vertices;
  TriangleSetup setup;
  std::int32_t TriVertex::*const channels[5] = {
      &TriVertex::r, &TriVertex::g, &TriVertex::b, &TriVertex::u, &TriVertex::v};
  const bool interpolated[5] = {
      primitive.gouraud, primitive.gouraud, primitive.gouraud, primitive.textured, primitive.textured};
  for (int c = 0; c < 5; c++) {
    if (interpolated[c]) {
      setup.dx[c] = static_cast<std::uint32_t>(calcis(vertices, channels[c], &TriVertex::y) * 4096 / walk->denom) << 12;
      setup.dy[c] = static_cast<std::uint32_t>(calcis(vertices, &TriVertex::x, channels[c]) * 4096 / walk->denom) << 12;
    }
  }
  const TriVertex &coreVertex = vertices[walk->core];
  const auto uvBias = static_cast<std::uint32_t>(2048 / s);
  for (int c = 0; c < 5; c++) {
    const auto value = static_cast<std::uint32_t>(coreVertex.*channels[c]);
    setup.base[c] = ((value << 12) + (c < 3 ? 2048u : uvBias)) << 12;
  }
  if (s > 1) {
    const auto offset = static_cast<std::uint32_t>(4096 - 4096 / s) << 12;
    setup.base[3] += offU ? offset : 0u;
    setup.base[4] += offV ? offset : 0u;
  }
  // gpu.c's value at pixel (x, y): its core vertex's, the base's bias (half a step for colour, half a target pixel's
  // texel for u and v, and a flip's offset), then dx and dy a pixel (8.24). As a plane it lies half a pixel up and
  // left, where the hardware samples.
  Interpolant planes[5];
  constexpr double kFraction = 16777216.0;
  for (int c = 0; c < 5; c++) {
    const double dx = static_cast<std::int32_t>(setup.dx[c]) / kFraction;
    const double dy = static_cast<std::int32_t>(setup.dy[c]) / kFraction;
    const double bias =
        static_cast<double>(setup.base[c] & 0xFFFFFFu) / kFraction +
        static_cast<double>(((setup.base[c] >> 24) - static_cast<std::uint32_t>(coreVertex.*channels[c])) & 0xFFu);
    const double value = coreVertex.*channels[c] + bias;
    planes[c] = {value - dx * (coreVertex.x + 0.5) - dy * (coreVertex.y + 0.5), dx, dy};
  }
  for (int c = 0; c < 5; c++) {
    setup.base[c] += setup.dx[c] * static_cast<std::uint32_t>(-coreVertex.x);
    setup.base[c] += setup.dy[c] * static_cast<std::uint32_t>(-coreVertex.y);
  }

  // gpu.c plots 11-bit positions: the triangle draws moved by the wrap of its top-left corner. A margin canvas
  // continues the picture past VRAM's columns instead.
  const std::int64_t half = static_cast<std::int64_t>(kVramWidth) * s;
  const std::int32_t minX = std::min({scaled[0].x, scaled[1].x, scaled[2].x});
  const std::int32_t minY = std::min({scaled[0].y, scaled[1].y, scaled[2].y});
  const auto shiftY = static_cast<double>(wrapSigned(minY, half) - minY);
  // The texels the polygon samples: from its vertices' lowest to one short of their highest, as DuckStation limits
  // them, so an edge pixel the hardware covers past gpu.c's walk repeats the polygon's own texel.
  const auto texelLimits = [&](std::int32_t TriVertex::*channel) {
    const std::int32_t low = std::min({scaled[0].*channel, scaled[1].*channel, scaled[2].*channel});
    std::int32_t high = std::max({scaled[0].*channel, scaled[1].*channel, scaled[2].*channel});
    high -= high > low ? 1 : 0;
    return static_cast<std::uint32_t>(low & 0xFF) | (static_cast<std::uint32_t>(high & 0xFF) << 8);
  };
  const std::uint32_t texels = texelLimits(&TriVertex::u) | (texelLimits(&TriVertex::v) << 16);
  const bool sky = skyPolygons_ > 0;
  RecordOp op = sky ? skyOp(primitive) : primitiveOp(primitive, RecordOpKind::Triangle);
  std::optional<RecordOp> plane;
  // The UI layer has its own scale, so it never meets the world's depth.
  if (depthTest_ != nullptr && !sky && !(pass_ == Pass::Crop && cropUi_)) {
    if (const std::optional<present::DepthMark> mark = depthTest_->tests(primitive)) {
      op[kOpFlags] |= kOpDepthTest | (mark->order == present::DepthOrder::Object  ? kOpDepthObject
                                      : mark->order == present::DepthOrder::Model ? kOpDepthModel
                                                                                  : 0u);
      if (plan_.shadow != nullptr && sharesNearer(primitive, firstVertex)) {
        op[kOpFlags] |= kOpShadow;
      }
      plane = depthPlane(primitive, firstVertex, *mark);
      if (mark->order == present::DepthOrder::Model) {
        (*plane)[kDepthModel] = modelId(mark->model);
      }
    }
  }
  for (const PlaneClip &planeClip : planeClips(primitive.state)) {
    target(planeClip.plane);
    const Clip &clip = planeClip.clip;
    const double shiftX = unwraps(planeClip.plane) ? 0.0 : static_cast<double>(wrapSigned(minX, half) - minX);
    ClipPolygon polygon{};
    for (std::size_t v = 0; v < 3; v++) {
      polygon.at(v) = {scaled[v].x + shiftX, scaled[v].y + shiftY};
    }
    const std::array<ClipPoint, 3> triangle{polygon[0], polygon[1], polygon[2]};
    const int corners = clipPolygon(polygon,
                                    3,
                                    clip.x0 * s,
                                    clip.y0 * s,
                                    (clip.x1 + 1) * static_cast<double>(s),
                                    (clip.y1 + 1) * static_cast<double>(s));
    for (int k = 1; k + 1 < corners; k++) {
      const ClipPoint fan[3] = {
          polygon[0], polygon.at(static_cast<std::size_t>(k)), polygon.at(static_cast<std::size_t>(k) + 1)};
      const RecordRect bounds =
          placeTriangle(fan, triangle.data(), planes, shiftX, shiftY, texels, plane ? &*plane : nullptr);
      if (!nativeWalk) {
        reaches_ = true;
        markReached(nativeReach(bounds, s));
      }
    }
    if (!nativeWalk) {
      continue;
    }
    const bool canvas = unwraps(planeClip.plane);
    for (int i = 0; i < 2; i++) {
      const TrianglePart &nativePart = nativeWalk->parts[i];
      const int nativeLow = std::max(nativePart.rowLow, clip.y0);
      const int nativeHigh = std::min(nativePart.rowHigh, clip.y1 + 1);
      reaches_ = reaches_ || nativeLow < nativeHigh;
      for (int row = nativeLow; row < nativeHigh; row++) {
        const RecordRect covered = coveredColumns(nativePart, {clip.x0, row, clip.x1 + 1, row + 1}, canvas);
        if (covered.x0 < covered.x1) {
          markWrittenRow(covered);
        }
      }
    }
  }
  target(0);
  if (primitive.textured && (!sampling_ || sampling_->plane != 0)) {
    // Every covered pixel lies within a pixel of the vertices' hull, where the interpolant is linear.
    TexelRange ranges[2];
    for (int c = 3; c < 5; c++) {
      const auto dx = static_cast<std::int64_t>(static_cast<std::int32_t>(setup.dx[c]));
      const auto dy = static_cast<std::int64_t>(static_cast<std::int32_t>(setup.dy[c]));
      std::int64_t low = INT64_MAX;
      std::int64_t high = INT64_MIN;
      for (int v = 0; v < 3; v++) {
        const std::int64_t at = static_cast<std::int64_t>(setup.base[c]) + dx * vertices[v].x + dy * vertices[v].y;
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
  commit(op, !sky && (primitive.semiTransparent || primitive.state.maskCheck), plane ? &*plane : nullptr);
}

// gpu_sprite.c DrawSprite. The op keeps the unclipped origin; u and v wrap at 256 either way.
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
  for (const PlaneClip &planeClip : planeClips(primitive.state)) {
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
  commit(op, primitive.semiTransparent || primitive.state.maskCheck);
}

// gpu_line.c DrawLine: the pixels are walked here and drawn as single-pixel rects.
void RecordPlanner::Builder::addLine(const DrawPrimitive &primitive) {
  present::RecordVertex p0 = primitive.vertices[0];
  present::RecordVertex p1 = primitive.vertices[1];
  const int deltaX = std::abs(p1.x - p0.x);
  const int deltaY = std::abs(p1.y - p0.y);
  if (deltaX >= kVramWidth || deltaY >= kVramHeight) {
    return;
  }
  lines_++;
  const int k = std::max(deltaX, deltaY);
  if (p0.x > p1.x && k != 0) {
    std::swap(p0, p1);
  }
  std::int64_t dxdk = 0;
  std::int64_t dydk = 0;
  std::int32_t drdk = 0;
  std::int32_t dgdk = 0;
  std::int32_t dbdk = 0;
  if (k != 0) {
    dxdk = lineDivide(p1.x - p0.x, k);
    dydk = lineDivide(p1.y - p0.y, k);
    if (primitive.gouraud) {
      drdk = static_cast<std::int32_t>(static_cast<std::uint32_t>(p1.r - p0.r) << 12) / k;
      dgdk = static_cast<std::int32_t>(static_cast<std::uint32_t>(p1.g - p0.g) << 12) / k;
      dbdk = static_cast<std::int32_t>(static_cast<std::uint32_t>(p1.b - p0.b) << 12) / k;
    }
  }
  std::uint64_t x = (static_cast<std::uint64_t>(static_cast<std::int64_t>(p0.x)) << 32) | (1ull << 31);
  std::uint64_t y = (static_cast<std::uint64_t>(static_cast<std::int64_t>(p0.y)) << 32) | (1ull << 31);
  x -= 1024;
  if (dydk < 0) {
    y -= 1024;
  }
  std::uint32_t r = (static_cast<std::uint32_t>(p0.r) << 12) | 2048u;
  std::uint32_t g = (static_cast<std::uint32_t>(p0.g) << 12) | 2048u;
  std::uint32_t b = (static_cast<std::uint32_t>(p0.b) << 12) | 2048u;
  const PlaneClips clips = planeClips(primitive.state);
  const int s = scale_;
  for (int i = 0; i <= k; i++) {
    // Each native pixel of the walk drawn at the line's place there.
    const float along = k == 0 ? 0.0f : static_cast<float>(i) / static_cast<float>(k);
    const std::int32_t shiftX = placeOffset(p0.subX + (p1.subX - p0.subX) * along, s);
    const std::int32_t shiftY = placeOffset(p0.subY + (p1.subY - p0.subY) * along, s);
    const int px = static_cast<int>((x >> 32) & 2047u);
    const auto unwrappedX = static_cast<int>(static_cast<std::int64_t>(x) >> 32);
    const int py = static_cast<int>((y >> 32) & 2047u);
    if (pass_ == Pass::Crop || !skipsRow(primitive.state, py)) {
      const std::uint32_t cr = primitive.gouraud ? static_cast<std::uint8_t>(r >> 12) : p0.r;
      const std::uint32_t cg = primitive.gouraud ? static_cast<std::uint8_t>(g >> 12) : p0.g;
      const std::uint32_t cb = primitive.gouraud ? static_cast<std::uint8_t>(b >> 12) : p0.b;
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
    x += static_cast<std::uint64_t>(dxdk);
    y += static_cast<std::uint64_t>(dydk);
    r += static_cast<std::uint32_t>(drdk);
    g += static_cast<std::uint32_t>(dgdk);
    b += static_cast<std::uint32_t>(dbdk);
  }
  target(0);
  commit(primitiveOp(primitive, RecordOpKind::LinePixel), primitive.semiTransparent || primitive.state.maskCheck);
}

void RecordPlanner::Builder::addCanvasMargins(const DrawPrimitive &primitive) {
  const std::optional<AxisRectangle> flat = axisRectangle(primitive);
  // A flat colour, or the captured picture, which the margin holds too.
  const bool placeFree = !primitive.gouraud && (!primitive.textured || sampling_);
  if (!flat || !placeFree || flat->subX0 != 0.0f || flat->subX1 != 0.0f) {
    return;
  }
  const RecordRect &rect = flat->rect;
  const int s = plan_.scale;
  for (const PlaneClip &planeClip : planeClips(primitive.state)) {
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
  commit(primitiveOp(primitive, RecordOpKind::Sprite), primitive.semiTransparent || primitive.state.maskCheck);
}

void RecordPlanner::Builder::addFill(const present::VramFill &fill) {
  const WrappedRects rects = wrappedRects({fill.x, fill.y, fill.width, fill.height});
  emitTransferRects(rects);
  emitCropTransferRects(rects, false);
  // A fill across the buffer's columns clears the canvas's whole width on those rows.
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
  RecordOp op{};
  op[kOpFlags] = static_cast<std::uint32_t>(RecordOpKind::Fill);
  if (fill.skipRowParity >= 0) {
    op[kOpFlags] |= kOpSkipRows | (fill.skipRowParity != 0 ? kOpSkipParity : 0u);
  }
  op[kOpColour] = fill.value;
  commit(op, false);
}

void RecordPlanner::Builder::addCopy(const present::VramCopy &copy) {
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
  // gpu.c copies row by row through a 128-pixel buffer; an overlapping copy sees its own writes.
  constexpr int kChunk = 128;
  for (int row = 0; row < copy.height; row++) {
    for (int column = 0; column < copy.width; column += kChunk) {
      const int width = std::min(kChunk, copy.width - column);
      copyPart({copy.srcX + column, copy.srcY + row}, {copy.dstX + column, copy.dstY + row, width, 1});
    }
  }
}

void RecordPlanner::Builder::addUpload(const present::VramUpload &upload) {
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
    // The capture sees every op before it and replaces the one the rest of the record would sample.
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
  for (const present::RecordEntry &entry : record.entries()) {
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
