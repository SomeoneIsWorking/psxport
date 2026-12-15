// record_raster_regions.h — native VRAM rectangles for the record planner: wrapping and written bits.
#pragma once

#include "record_geometry.h"
#include "record_raster_setup.h"
#include "vram_bitmap.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <utility>
#include <vector>

namespace psx::gpu {

inline int positiveMod(int value, int modulus) {
  const int wrapped = value % modulus;
  return wrapped < 0 ? wrapped + modulus : wrapped;
}

// `value / divisor` rounded down, for a positive divisor. A power of two shifts: `>>` floors negatives too.
inline int floorDivide(int value, int divisor) {
  if ((divisor & (divisor - 1)) == 0) {
    return value >> std::countr_zero(static_cast<unsigned>(divisor));
  }
  return value / divisor - (value % divisor < 0 ? 1 : 0);
}

// llround of a value within 2^52, without its call: the fraction past its whole part is exact.
inline std::int64_t roundHalfAway(double value) {
  const auto whole = static_cast<std::int64_t>(value);
  const double fraction = value - static_cast<double>(whole);
  return whole + (fraction >= 0.5 ? 1 : 0) - (fraction <= -0.5 ? 1 : 0);
}

// std::floor and std::ceil of a value within 2^52 as a whole number, without their call.
inline std::int64_t floorWhole(double value) {
  const auto whole = static_cast<std::int64_t>(value);
  return whole - (static_cast<double>(whole) > value ? 1 : 0);
}
inline std::int64_t ceilWhole(double value) {
  const auto whole = static_cast<std::int64_t>(value);
  return whole + (static_cast<double>(whole) < value ? 1 : 0);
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

// Pixels of a plane (VRAM or a canvas, at most VRAM-sized) the open batch writes or the record reads, and the bounds
// of every pixel they may change. Rects are kept as given and marked into bits only when an ask lands on a tile one of
// them covers, so an ask beside the marks (a texture page beside the drawn buffer) walks no rows.
class WrittenMap {
public:
  bool any(const RecordRect &rect) {
    if (!overlaps(rect) || !meetsTiles(rect)) {
      return false;
    }
    for (const RecordRect &pending : pending_) {
      bits_.mark(pending.y0, pending.y1, {pending.x0, pending.x1});
    }
    pending_.clear();
    tiled_ = 0;
    const int y0 = std::max(rect.y0, bounds_.y0);
    const int y1 = std::min(rect.y1, bounds_.y1);
    const int x0 = std::max(rect.x0, bounds_.x0);
    const int x1 = std::min(rect.x1, bounds_.x1);
    return bits_.any(y0, y1, {x0, x1});
  }

  void mark(const RecordRect &rect) {
    if (rect.x1 <= rect.x0 || rect.y1 <= rect.y0) {
      return;
    }
    if (pending_.empty() || !(pending_.back() == rect)) {
      pending_.push_back(rect);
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
    pending_.clear();
    tiled_ = 0;
    bits_.clear();
    tiles_.fill(0);
    empty_ = true;
  }

private:
  static constexpr int kTileShift = 4; // 16-pixel tiles: 64 a row band
  static constexpr int kBands = kVramHeight >> kTileShift;

  // A rect's tile bands, inclusive, and its tile columns as a mask.
  struct TileSpan {
    int y0 = 0;
    int y1 = -1;
    std::uint64_t columns = 0;
  };
  static TileSpan tileSpan(const RecordRect &rect) {
    const int x0 = std::clamp(rect.x0, 0, kVramWidth - 1) >> kTileShift;
    const int x1 = std::clamp(rect.x1 - 1, 0, kVramWidth - 1) >> kTileShift;
    const std::uint64_t below = x1 == 63 ? ~std::uint64_t{0} : (std::uint64_t{1} << (x1 + 1)) - 1u;
    return {std::clamp(rect.y0, 0, kVramHeight - 1) >> kTileShift,
            std::clamp(rect.y1 - 1, 0, kVramHeight - 1) >> kTileShift,
            below & ~((std::uint64_t{1} << x0) - 1u)};
  }
  // Tiles are marked from pending_ when asked, so a map never asked marks none.
  bool meetsTiles(const RecordRect &rect) {
    for (; tiled_ < pending_.size(); tiled_++) {
      const TileSpan marked = tileSpan(pending_[tiled_]);
      for (int band = marked.y0; band <= marked.y1; band++) {
        tiles_[static_cast<std::size_t>(band)] |= marked.columns;
      }
    }
    const TileSpan span = tileSpan(rect);
    for (int band = span.y0; band <= span.y1; band++) {
      if ((tiles_[static_cast<std::size_t>(band)] & span.columns) != 0) {
        return true;
      }
    }
    return false;
  }

  std::array<std::uint64_t, kBands> tiles_{}; // per 16-row band, the 16-column tiles a marked rect covers
  std::vector<RecordRect> pending_;           // marked, not yet in bits_
  std::size_t tiled_ = 0;                     // pending_ rects already in tiles_
  VramBitmap bits_;
  RecordRect bounds_;
  bool empty_ = true;
};

// Shapes' triangles placed as the hardware rasterizes them: counter-clockwise corners on its sub-pixel grid. A shape is
// placed once a plan, and every set that tests or holds it (depth groups, blend syncs) refers to it here.
class PlacedStore {
public:
  // A shape's triangles in the store: none when it has no interior.
  struct Range {
    std::uint32_t first = 0;
    std::uint32_t count = 0;
  };

  // `shape`'s triangles. `whole`: its corners lie on whole target pixels, so they place without rounding. A smooth
  // patch places as its flat triangle: welded neighbours' curves meet as their flat edges do.
  Range place(const RecordShape &shape, bool whole) {
    const auto first = static_cast<std::uint32_t>(triangles_.size());
    if (shape.kind == kShapeTriangle || shape.kind == kShapeSmooth) {
      std::array<std::int64_t, 6> xy{};
      for (std::size_t i = 0; i < 3; i++) {
        xy.at(2 * i) =
            whole ? static_cast<std::int64_t>(shape.corners.at(i).x) * kSubpixel : subpixel(shape.corners.at(i).x);
        xy.at(2 * i + 1) =
            whole ? static_cast<std::int64_t>(shape.corners.at(i).y) * kSubpixel : subpixel(shape.corners.at(i).y);
      }
      add(xy);
    } else {
      const std::int64_t x0 = std::int64_t{shape.x0} * kSubpixel;
      const std::int64_t y0 = std::int64_t{shape.y0} * kSubpixel;
      const std::int64_t x1 = std::int64_t{shape.x1} * kSubpixel;
      const std::int64_t y1 = std::int64_t{shape.y1} * kSubpixel;
      add({x0, y0, x1, y0, x1, y1});
      add({x0, y0, x1, y1, x0, y1});
    }
    return {first, static_cast<std::uint32_t>(triangles_.size()) - first};
  }

  // Whether some sample may lie inside one of `a`'s triangles and one of `b`'s.
  bool meets(Range a, Range b) const {
    for (std::uint32_t i = a.first; i < a.first + a.count; i++) {
      for (std::uint32_t j = b.first; j < b.first + b.count; j++) {
        if (interiorsMeet(triangles_[i], triangles_[j])) {
          return true;
        }
      }
    }
    return false;
  }

  void clear() {
    triangles_.clear();
  }

private:
  friend class PlacedTriangles;

  // The hardware's sub-pixel grid: 8 bits.
  static constexpr std::int64_t kSubpixel = 256;

  // Corners and their bounds; sub-pixel units of a plane stay well within 32 bits.
  struct Placed {
    std::array<std::int32_t, 3> x{};
    std::array<std::int32_t, 3> y{};
    std::int32_t x0 = 0;
    std::int32_t y0 = 0;
    std::int32_t x1 = 0;
    std::int32_t y1 = 0;
  };

  static std::int64_t subpixel(float value) {
    return roundHalfAway(static_cast<double>(value) * static_cast<double>(kSubpixel));
  }

  void add(const std::array<std::int64_t, 6> &xy) {
    Placed placed;
    for (std::size_t i = 0; i < 3; i++) {
      placed.x.at(i) = static_cast<std::int32_t>(xy.at(2 * i));
      placed.y.at(i) = static_cast<std::int32_t>(xy.at(2 * i + 1));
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
    triangles_.push_back(placed);
  }

  // Twice the signed area of edge `i` of `t` and the point (x, y): positive inside a counter-clockwise triangle.
  static std::int64_t cross(const Placed &t, std::size_t i, std::int64_t x, std::int64_t y) {
    const std::size_t j = (i + 1) % 3;
    return (std::int64_t{t.x.at(j)} - t.x.at(i)) * (y - t.y.at(i)) -
           (std::int64_t{t.y.at(j)} - t.y.at(i)) * (x - t.x.at(i));
  }

  // Whether an edge of `a` has all of `b` outside it. A corner of `b` within a sub-pixel of the edge's line counts as
  // inside unless it is one of the edge's own corners, so a T-junction the hardware rounds either way is not trusted.
  static bool separates(const Placed &a, const Placed &b) {
    for (std::size_t i = 0; i < 3; i++) {
      const std::size_t j = (i + 1) % 3;
      const std::int64_t reach =
          std::max(std::llabs(std::int64_t{a.x.at(j)} - a.x.at(i)), std::llabs(std::int64_t{a.y.at(j)} - a.y.at(i)));
      bool outside = true;
      for (std::size_t k = 0; k < 3 && outside; k++) {
        outside = cross(a, i, b.x.at(k), b.y.at(k)) < -reach || (b.x.at(k) == a.x.at(i) && b.y.at(k) == a.y.at(i)) ||
                  (b.x.at(k) == a.x.at(j) && b.y.at(k) == a.y.at(j));
      }
      if (outside) {
        return true;
      }
    }
    return false;
  }

  static bool boundsMeet(const Placed &a, const Placed &b) {
    return a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1;
  }

  static bool interiorsMeet(const Placed &a, const Placed &b) {
    return boundsMeet(a, b) && !separates(a, b) && !separates(b, a);
  }

  std::vector<Placed> triangles_;
};

// One plane's set of triangles from a PlacedStore. A shape meets them when its interior may share a sample with one of
// theirs: disjoint interiors share none under the fill rule. Candidates come from a grid of cells kCellPixels native
// pixels square at the plan's scale, clamped to kGridColumns by kGridRows; a member enters the grid only when a shape
// is asked about, so a set cleared unasked costs its members alone.
class PlacedTriangles {
  using Placed = PlacedStore::Placed;

public:
  using Range = PlacedStore::Range;

  PlacedTriangles() {
    heads_.fill(kNoLink);
  }

  // Empties the set for a plan at `scale` whose shapes `store` holds.
  void setScale(int scale, const PlacedStore &store) {
    clear();
    store_ = &store;
    cell_ = static_cast<std::int64_t>(kCellPixels) * scale * PlacedStore::kSubpixel;
    cellShift_ = (cell_ & (cell_ - 1)) == 0 ? std::countr_zero(static_cast<std::uint64_t>(cell_)) : -1;
  }

  bool meets(Range shape) {
    for (std::uint32_t t = shape.first; t < shape.first + shape.count; t++) {
      const Placed &placed = store_->triangles_[t];
      if (members_.empty() || placed.x0 >= bounds_.x1 || bounds_.x0 >= placed.x1 || placed.y0 >= bounds_.y1 ||
          bounds_.y0 >= placed.y1) {
        continue;
      }
      for (; indexed_ < members_.size(); indexed_++) {
        index(static_cast<std::uint32_t>(indexed_));
      }
      ++counts_.queries;
      if (++query_ == 0) {
        std::ranges::fill(seen_, 0);
        query_ = 1;
      }
      const Cells cells = cellsOf(placed);
      for (int cy = cells.y0; cy <= cells.y1; cy++) {
        for (int cx = cells.x0; cx <= cells.x1; cx++) {
          for (std::int32_t link = heads_[cellIndex(cx, cy)]; link != kNoLink;) {
            const Link &entry = links_[static_cast<std::size_t>(link)];
            if (seen_[entry.member] != query_) {
              seen_[entry.member] = query_;
              ++counts_.candidates;
              // The bounds here, inline; the interior test is a call.
              const Placed &candidate = member(entry.member);
              if (PlacedStore::boundsMeet(candidate, placed) && PlacedStore::interiorsMeet(candidate, placed)) {
                return true;
              }
            }
            link = entry.next;
          }
        }
      }
    }
    return false;
  }

  void add(Range shape) {
    for (std::uint32_t t = shape.first; t < shape.first + shape.count; t++) {
      const Placed &placed = store_->triangles_[t];
      if (members_.empty()) {
        bounds_ = placed;
      } else {
        bounds_.x0 = std::min(bounds_.x0, placed.x0);
        bounds_.y0 = std::min(bounds_.y0, placed.y0);
        bounds_.x1 = std::max(bounds_.x1, placed.x1);
        bounds_.y1 = std::max(bounds_.y1, placed.y1);
      }
      members_.push_back(t);
      seen_.push_back(0);
    }
  }

  // Grid queries made and members tested by them, since the last take.
  struct Counts {
    std::uint64_t queries = 0;
    std::uint64_t candidates = 0;
  };
  Counts takeCounts() {
    return std::exchange(counts_, {});
  }

  void clear() {
    for (const std::size_t cell : touched_) {
      heads_[cell] = kNoLink;
    }
    touched_.clear();
    links_.clear();
    members_.clear();
    seen_.clear();
    indexed_ = 0;
  }

private:
  static constexpr int kCellPixels = 32;
  static constexpr int kGridColumns = 64;
  static constexpr int kGridRows = 32;
  static constexpr std::int32_t kNoLink = -1;

  // A member in a cell, and the cell's next.
  struct Link {
    std::uint32_t member = 0;
    std::int32_t next = kNoLink;
  };
  // Inclusive cell columns and rows.
  struct Cells {
    int x0 = 0;
    int y0 = 0;
    int x1 = 0;
    int y1 = 0;
  };

  const Placed &member(std::uint32_t member) const {
    return store_->triangles_[members_[member]];
  }

  static std::int64_t floorDiv(std::int64_t value, std::int64_t divisor) {
    const std::int64_t quotient = value / divisor;
    return quotient * divisor > value ? quotient - 1 : quotient;
  }

  // Clamping keeps overlapping spans overlapping, so a triangle past the grid only costs candidates.
  Cells cellsOf(const Placed &placed) const {
    // A power-of-two cell shifts: `>>` floors negatives too.
    const auto cellOf = [this](std::int64_t at) {
      return cellShift_ >= 0 ? at >> cellShift_ : floorDiv(at, cell_);
    };
    const auto column = [&](std::int64_t x) {
      return static_cast<int>(std::clamp<std::int64_t>(cellOf(x), 0, kGridColumns - 1));
    };
    const auto row = [&](std::int64_t y) {
      return static_cast<int>(std::clamp<std::int64_t>(cellOf(y), 0, kGridRows - 1));
    };
    return {column(placed.x0), row(placed.y0), column(placed.x1), row(placed.y1)};
  }

  // Links member `member` into every cell it reaches.
  void index(std::uint32_t member) {
    const Cells cells = cellsOf(this->member(member));
    for (int cy = cells.y0; cy <= cells.y1; cy++) {
      for (int cx = cells.x0; cx <= cells.x1; cx++) {
        std::int32_t &head = heads_[cellIndex(cx, cy)];
        if (head == kNoLink) {
          touched_.push_back(cellIndex(cx, cy));
        }
        links_.push_back(Link{member, head});
        head = static_cast<std::int32_t>(links_.size() - 1);
      }
    }
  }

  static std::size_t cellIndex(int cx, int cy) {
    return static_cast<std::size_t>(cy) * kGridColumns + static_cast<std::size_t>(cx);
  }

  const PlacedStore *store_ = nullptr;
  std::int64_t cell_ = kCellPixels * PlacedStore::kSubpixel;
  int cellShift_ = std::countr_zero(
      static_cast<std::uint64_t>(kCellPixels * PlacedStore::kSubpixel)); // log2 of cell_, -1 when not a power of two
  std::vector<std::uint32_t> members_;                                   // store indices
  std::size_t indexed_ = 0;                                              // members in the grid
  Placed bounds_;                                                        // every member's bounds
  std::vector<std::uint32_t> seen_;                                      // the last query that tested each member
  std::uint32_t query_ = 0;
  std::array<std::int32_t, static_cast<std::size_t>(kGridColumns) * kGridRows> heads_{}; // each cell's last link
  std::vector<Link> links_;
  std::vector<std::size_t> touched_; // cells holding links
  Counts counts_;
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
