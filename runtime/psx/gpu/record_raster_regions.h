// record_raster_regions.h — native VRAM rectangles for the record planner: wrapping and written bits.
#pragma once

#include "record_geometry.h"
#include "vram_bitmap.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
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

// Native pixels of a plane: the whole of `bounds`, or one column run per row from bounds.y0.
struct RowArea {
  RecordRect bounds;
  std::span<const ColumnRun> rows;
};

// Calls `visit(rect)` for each rect of `area`: its bounds, or each row.
template <typename Visit> void forEachRect(const RowArea &area, Visit visit) {
  if (area.rows.empty()) {
    visit(area.bounds);
    return;
  }
  int y = area.bounds.y0;
  for (const ColumnRun &run : area.rows) {
    visit(RecordRect{run.x0, y, run.x1, y + 1});
    y++;
  }
}

// The areas one op covers, each on its plane.
class AreaList {
public:
  struct Entry {
    int plane = 0;
    RowArea area;
  };

  void rect(int plane, const RecordRect &rect) {
    areas_.push_back(Stored{plane, rect, 0, 0});
  }

  // Row `y`'s columns, not empty; the row after the last area's on the same plane joins it.
  void row(int plane, int y, ColumnRun run) {
    if (areas_.empty() || areas_.back().rows == 0 || areas_.back().plane != plane || areas_.back().bounds.y1 != y) {
      areas_.push_back(Stored{plane, {run.x0, y, run.x1, y}, static_cast<std::uint32_t>(runs_.size()), 0});
    }
    Stored &area = areas_.back();
    runs_.push_back(run);
    area.rows++;
    area.bounds = {std::min(area.bounds.x0, run.x0), area.bounds.y0, std::max(area.bounds.x1, run.x1), y + 1};
  }

  std::size_t size() const {
    return areas_.size();
  }
  Entry operator[](std::size_t i) const {
    const Stored &area = areas_[i];
    return {area.plane, {area.bounds, std::span(runs_).subspan(area.first, area.rows)}};
  }

  void clear() {
    areas_.clear();
    runs_.clear();
  }

private:
  struct Stored {
    int plane = 0;
    RecordRect bounds;
    std::uint32_t first = 0;
    std::uint32_t rows = 0; // 0: the whole of bounds
  };
  std::vector<Stored> areas_;
  std::vector<ColumnRun> runs_;
};

// Bits of a plane (VRAM or a canvas, at most VRAM-sized) written by the ops of the open batch, and the
// bounds of every pixel they change.
class WrittenMap {
public:
  bool any(const RowArea &area) const {
    if (area.rows.empty()) {
      return any(area.bounds);
    }
    if (!overlaps(area.bounds)) {
      return false;
    }
    const int y0 = std::max(area.bounds.y0, bounds_.y0);
    const int y1 = std::min(area.bounds.y1, bounds_.y1);
    for (int y = y0; y < y1; y++) {
      const ColumnRun &run = area.rows[static_cast<std::size_t>(y - area.bounds.y0)];
      if (bits_.any(y, {std::max(run.x0, bounds_.x0), std::min(run.x1, bounds_.x1)})) {
        return true;
      }
    }
    return false;
  }

  void mark(const RowArea &area) {
    if (area.rows.empty()) {
      mark(area.bounds);
      return;
    }
    int y = area.bounds.y0;
    for (const ColumnRun &run : area.rows) {
      bits_.mark(y++, run);
    }
    extend(area.bounds);
  }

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
