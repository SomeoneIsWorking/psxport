// record_raster_regions.h — native VRAM rectangles for the record planner: wrapping and written bits.
#pragma once

#include "record_geometry.h"
#include "record_raster_setup.h"
#include "vram_bitmap.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

namespace psx::gpu {

inline int positiveMod(int value, int modulus) {
  const int wrapped = value % modulus;
  return wrapped < 0 ? wrapped + modulus : wrapped;
}

inline int floorDivide(int value, int divisor) {
  return (value - positiveMod(value, divisor)) / divisor;
}

// The native pixels a rect of scaled pixels reaches.
inline RecordRect nativeReach(const RecordRect &scaled, int scale) {
  return {floorDivide(scaled.x0, scale),
          floorDivide(scaled.y0, scale),
          floorDivide(scaled.x1 + scale - 1, scale),
          floorDivide(scaled.y1 + scale - 1, scale)};
}

// At most N values, held inline.
template <typename T, std::size_t N> class FixedList {
public:
  void push_back(const T &value) {
    items_[count_++] = value;
  }
  const T *begin() const {
    return items_.data();
  }
  const T *end() const {
    return items_.data() + count_;
  }

private:
  std::array<T, N> items_{};
  std::size_t count_ = 0;
};

// Bits of a plane (VRAM or a canvas, at most VRAM-sized) written by the ops of the open batch, and the
// bounds of every pixel they change.
class WrittenMap {
public:
  bool any(const RecordRect &rect) const {
    if (!overlaps(rect)) {
      return false;
    }
    const int y0 = std::max(rect.y0, bounds_.y0);
    const int y1 = std::min(rect.y1, bounds_.y1);
    const int x0 = std::max(rect.x0, bounds_.x0);
    const int x1 = std::min(rect.x1, bounds_.x1);
    for (int y = y0; y < y1; y++) {
      if (bits_.any(y, {x0, x1})) {
        return true;
      }
    }
    return false;
  }

  void mark(const RecordRect &rect) {
    if (rect.x1 <= rect.x0 || rect.y1 <= rect.y0) {
      return;
    }
    for (int y = rect.y0; y < rect.y1; y++) {
      bits_.mark(y, {rect.x0, rect.x1});
    }
    extend(rect);
  }

  // Grows the bounds alone: pixels the batch may change that no read is tested against.
  void extend(const RecordRect &rect) {
    if (rect.x1 <= rect.x0 || rect.y1 <= rect.y0) {
      return;
    }
    if (empty_) {
      bounds_ = rect;
      empty_ = false;
    } else {
      bounds_ = RecordRect{std::min(bounds_.x0, rect.x0),
                           std::min(bounds_.y0, rect.y0),
                           std::max(bounds_.x1, rect.x1),
                           std::max(bounds_.y1, rect.y1)};
    }
  }

  bool empty() const {
    return empty_;
  }
  // Whether `rect` meets the bounds.
  bool overlaps(const RecordRect &rect) const {
    return !empty_ && rect.x1 > rect.x0 && rect.y1 > rect.y0 && rect.x1 > bounds_.x0 && rect.x0 < bounds_.x1 &&
           rect.y1 > bounds_.y0 && rect.y0 < bounds_.y1;
  }
  RecordRect bounds() const {
    return bounds_;
  }

  void clear() {
    if (empty_) {
      return;
    }
    bits_.clear();
    empty_ = true;
  }

private:
  VramBitmap bits_;
  RecordRect bounds_;
  bool empty_ = true;
};

// One plane's triangles, placed as the hardware rasterizes them. A shape meets them when its interior may share a
// sample with one of theirs: disjoint interiors share none under the fill rule. Candidates come from a grid of cells
// kCellPixels native pixels square at the plan's scale.
class PlacedTriangles {
public:
  void setScale(int scale) {
    clear();
    cell_ = static_cast<std::int64_t>(kCellPixels) * scale * kSubpixel;
  }

  bool meets(const RecordShape &shape) {
    bool met = false;
    forEachTriangle(shape, [&](const Placed &placed) {
      if (++query_ == 0) {
        std::ranges::fill(seen_, 0);
        query_ = 1;
      }
      forEachCell(placed, [&](std::vector<std::uint32_t> &members) {
        for (std::size_t k = 0; k < members.size() && !met; k++) {
          const std::uint32_t member = members[k];
          if (seen_[member] != query_) {
            seen_[member] = query_;
            met = interiorsMeet(members_[member], placed);
          }
        }
      });
    });
    return met;
  }

  void add(const RecordShape &shape) {
    forEachTriangle(shape, [this](const Placed &placed) {
      const auto index = static_cast<std::uint32_t>(members_.size());
      members_.push_back(placed);
      seen_.push_back(0);
      forEachCell(placed, [&](std::vector<std::uint32_t> &members) {
        if (members.empty()) {
          touched_.push_back(&members);
        }
        members.push_back(index);
      });
    });
  }

  void clear() {
    for (std::vector<std::uint32_t> *members : touched_) {
      members->clear();
    }
    touched_.clear();
    members_.clear();
    seen_.clear();
  }

private:
  // The hardware's sub-pixel grid: 8 bits.
  static constexpr std::int64_t kSubpixel = 256;
  static constexpr int kCellPixels = 32;

  // Counter-clockwise corners on the sub-pixel grid, and their bounds.
  struct Placed {
    std::array<std::int64_t, 3> x{};
    std::array<std::int64_t, 3> y{};
    std::int64_t x0 = 0;
    std::int64_t y0 = 0;
    std::int64_t x1 = 0;
    std::int64_t y1 = 0;
  };

  template <typename Visit> static void forEachTriangle(const RecordShape &shape, Visit visit) {
    if (shape.kind == kShapeTriangle) {
      const std::array<double, 6> xy{shape.corners[0].x,
                                     shape.corners[0].y,
                                     shape.corners[1].x,
                                     shape.corners[1].y,
                                     shape.corners[2].x,
                                     shape.corners[2].y};
      place(xy, visit);
      return;
    }
    const auto x0 = static_cast<double>(shape.x0);
    const auto y0 = static_cast<double>(shape.y0);
    const auto x1 = static_cast<double>(shape.x1);
    const auto y1 = static_cast<double>(shape.y1);
    place({x0, y0, x1, y0, x1, y1}, visit);
    place({x0, y0, x1, y1, x0, y1}, visit);
  }

  template <typename Visit> static void place(const std::array<double, 6> &xy, Visit visit) {
    Placed placed;
    for (std::size_t i = 0; i < 3; i++) {
      placed.x.at(i) = std::llround(xy.at(2 * i) * static_cast<double>(kSubpixel));
      placed.y.at(i) = std::llround(xy.at(2 * i + 1) * static_cast<double>(kSubpixel));
    }
    const std::int64_t area = cross(placed, 0, placed.x[2], placed.y[2]);
    if (area == 0) {
      return; // no interior, no sample
    }
    if (area < 0) {
      std::swap(placed.x[1], placed.x[2]);
      std::swap(placed.y[1], placed.y[2]);
    }
    placed.x0 = std::min({placed.x[0], placed.x[1], placed.x[2]});
    placed.y0 = std::min({placed.y[0], placed.y[1], placed.y[2]});
    placed.x1 = std::max({placed.x[0], placed.x[1], placed.x[2]});
    placed.y1 = std::max({placed.y[0], placed.y[1], placed.y[2]});
    visit(placed);
  }

  static std::int64_t floorDiv(std::int64_t value, std::int64_t divisor) {
    const std::int64_t quotient = value / divisor;
    return quotient * divisor > value ? quotient - 1 : quotient;
  }

  template <typename Visit> void forEachCell(const Placed &placed, Visit visit) {
    const std::int64_t cx1 = floorDiv(placed.x1, cell_);
    const std::int64_t cy1 = floorDiv(placed.y1, cell_);
    for (std::int64_t cy = floorDiv(placed.y0, cell_); cy <= cy1; cy++) {
      for (std::int64_t cx = floorDiv(placed.x0, cell_); cx <= cx1; cx++) {
        visit(cells_[(static_cast<std::uint64_t>(static_cast<std::uint32_t>(cx)) << 32) |
                     static_cast<std::uint32_t>(cy)]);
      }
    }
  }

  // Twice the signed area of edge `i` of `t` and the point (x, y): positive inside a counter-clockwise triangle.
  static std::int64_t cross(const Placed &t, std::size_t i, std::int64_t x, std::int64_t y) {
    const std::size_t j = (i + 1) % 3;
    return (t.x.at(j) - t.x.at(i)) * (y - t.y.at(i)) - (t.y.at(j) - t.y.at(i)) * (x - t.x.at(i));
  }

  // Whether an edge of `a` has all of `b` outside it. A corner of `b` within a sub-pixel of the edge's line counts as
  // inside unless it is one of the edge's own corners, so a T-junction the hardware rounds either way is not trusted.
  static bool separates(const Placed &a, const Placed &b) {
    for (std::size_t i = 0; i < 3; i++) {
      const std::size_t j = (i + 1) % 3;
      const std::int64_t reach = std::max(std::llabs(a.x.at(j) - a.x.at(i)), std::llabs(a.y.at(j) - a.y.at(i)));
      bool outside = true;
      for (std::size_t k = 0; k < 3 && outside; k++) {
        const bool corner =
            (b.x.at(k) == a.x.at(i) && b.y.at(k) == a.y.at(i)) || (b.x.at(k) == a.x.at(j) && b.y.at(k) == a.y.at(j));
        outside = corner || cross(a, i, b.x.at(k), b.y.at(k)) < -reach;
      }
      if (outside) {
        return true;
      }
    }
    return false;
  }

  static bool interiorsMeet(const Placed &a, const Placed &b) {
    return a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1 && !separates(a, b) && !separates(b, a);
  }

  std::int64_t cell_ = kCellPixels * kSubpixel;
  std::vector<Placed> members_;
  std::vector<std::uint32_t> seen_; // the last query that tested each member
  std::uint32_t query_ = 0;
  std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> cells_;
  std::vector<std::vector<std::uint32_t> *> touched_; // cells holding members
};

// Pixels read so far, asked only whether a rect meets them: reads are kept as rects and marked only when an ask
// lands inside their bounds, so a record that reads much and asks little marks little.
class ReadMap {
public:
  void mark(const RecordRect &rect) {
    if (rect.x1 <= rect.x0 || rect.y1 <= rect.y0 || (!pending_.empty() && pending_.back() == rect)) {
      return;
    }
    pending_.push_back(rect);
    marked_.extend(rect);
  }

  bool any(const RecordRect &rect) {
    if (!marked_.overlaps(rect)) {
      return false;
    }
    for (const RecordRect &read : pending_) {
      marked_.mark(read);
    }
    pending_.clear();
    return marked_.any(rect);
  }

  void clear() {
    pending_.clear();
    marked_.clear();
  }

private:
  std::vector<RecordRect> pending_; // read, not yet in marked_'s bits
  WrittenMap marked_;               // bounds of every read
};

// `length` units from `start` on a ring of `modulus` units.
struct RingRun {
  int start = 0;
  int length = 0;

  // At most two runs [first, second) inside [0, modulus).
  int split(int modulus, std::pair<int, int> out[2]) const {
    if (length <= 0) {
      return 0;
    }
    const int from = positiveMod(start, modulus);
    const int units = std::min(length, modulus);
    const int first = std::min(units, modulus - from);
    out[0] = {from, from + first};
    if (first == units) {
      return 1;
    }
    out[1] = {0, units - first};
    return 2;
  }

  bool overlaps(RingRun other, int modulus) const {
    std::pair<int, int> ra[2];
    std::pair<int, int> rb[2];
    const int na = split(modulus, ra);
    const int nb = other.split(modulus, rb);
    for (int i = 0; i < na; i++) {
      for (int j = 0; j < nb; j++) {
        if (ra[i].first < rb[j].second && rb[j].first < ra[i].second) {
          return true;
        }
      }
    }
    return false;
  }
};

using WrappedRects = FixedList<RecordRect, 4>;

// The native rectangles a wrapped VRAM rectangle covers.
inline WrappedRects wrappedRects(VramRect area) {
  std::pair<int, int> columns[2];
  std::pair<int, int> rows[2];
  const int nc = RingRun{area.x, area.width}.split(kVramWidth, columns);
  const int nr = RingRun{area.y, area.height}.split(kVramHeight, rows);
  WrappedRects rects;
  for (int r = 0; r < nr; r++) {
    for (int c = 0; c < nc; c++) {
      rects.push_back(RecordRect{columns[c].first, rows[r].first, columns[c].second, rows[r].second});
    }
  }
  return rects;
}

} // namespace psx::gpu
