// vram_bitmap.h — one bit per VRAM pixel, marked and tested a row's column run at a time.
#pragma once

#include "blob_codec.h"
#include "vram_rect.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace psx::gpu {

// Columns [x0, x1) of one row, 0 <= x0 <= x1 <= kVramWidth.
struct ColumnRun {
  int x0 = 0;
  int x1 = 0;
};

class VramBitmap {
public:
  VramBitmap() : words_(static_cast<std::size_t>(kVramHeight) * kWordsPerRow, 0) {}

  void mark(int row, ColumnRun run) {
    mark(row, row + 1, run);
  }

  // Columns `run` of rows [y0, y1).
  void mark(int y0, int y1, ColumnRun run) {
    if (run.x1 <= run.x0) {
      return;
    }
    markRows(y0, y1);
    forEachWord(y0, y1, run, [this](std::size_t index, std::uint64_t mask) {
      words_[index] |= mask;
      return false;
    });
  }
  // The same columns of the same rows in `a` and `b`, in one pass.
  static void mark(VramBitmap &a, VramBitmap &b, int y0, int y1, ColumnRun run) {
    if (run.x1 <= run.x0) {
      return;
    }
    a.markRows(y0, y1);
    b.markRows(y0, y1);
    std::uint64_t *aWords = a.words_.data();
    std::uint64_t *bWords = b.words_.data();
    forEachWord(y0, y1, run, [aWords, bWords](std::size_t index, std::uint64_t mask) {
      aWords[index] |= mask;
      bWords[index] |= mask;
      return false;
    });
  }

  void unmark(int row, ColumnRun run) {
    forEachWord(row, row + 1, run, [this](std::size_t index, std::uint64_t mask) {
      words_[index] &= ~mask;
      return false;
    });
  }
  bool test(VramPoint at) const {
    const auto column = static_cast<unsigned>(at.x);
    return ((words_[static_cast<std::size_t>(at.y) * kWordsPerRow + column / 64u] >> (column % 64u)) & 1u) != 0;
  }
  void set(VramPoint at, bool on) {
    const auto column = static_cast<unsigned>(at.x);
    std::uint64_t &word = words_[static_cast<std::size_t>(at.y) * kWordsPerRow + column / 64u];
    const std::uint64_t bit = std::uint64_t{1} << (column % 64u);
    if (on) {
      markedRows_[static_cast<std::size_t>(at.y) / 64u] |= std::uint64_t{1} << (static_cast<unsigned>(at.y) % 64u);
      word |= bit;
    } else {
      word &= ~bit;
    }
  }
  bool any(int row, ColumnRun run) const {
    return any(row, row + 1, run);
  }

  bool any(int y0, int y1, ColumnRun run) const {
    return forEachWord(y0, y1, run, [this](std::size_t index, std::uint64_t mask) {
      return (words_[index] & mask) != 0;
    });
  }

  // Every bit, as a machine state carries it.
  void save(psx::platform::BlobWriter &out) const {
    out.array(words_.data(), words_.size());
    out.array(markedRows_.data(), markedRows_.size());
  }
  bool load(psx::platform::BlobReader &in) {
    return in.array(words_.data(), words_.size()) && in.array(markedRows_.data(), markedRows_.size());
  }

  // Every pixel set.
  void fillAll() {
    std::fill(words_.begin(), words_.end(), ~std::uint64_t{0});
    markedRows_.fill(~std::uint64_t{0});
  }

  // Every pixel clear; only rows marked since the last clear are written.
  void clear() {
    for (std::size_t group = 0; group < markedRows_.size(); ++group) {
      for (std::uint64_t rows = markedRows_[group]; rows != 0; rows &= rows - 1u) {
        clearRow(static_cast<int>(group * 64u) + std::countr_zero(rows));
      }
      markedRows_[group] = 0;
    }
  }

private:
  static constexpr int kWordsPerRow = kVramWidth / 64;

  void clearRow(int row) {
    std::fill_n(words_.begin() + static_cast<std::ptrdiff_t>(row) * kWordsPerRow, kWordsPerRow, std::uint64_t{0});
  }

  // Rows [y0, y1) may hold a set bit.
  void markRows(int y0, int y1) {
    if (y1 <= y0) {
      return;
    }
    const int first = y0 / 64;
    const int last = (y1 - 1) / 64;
    for (int group = first; group <= last; group++) {
      const int low = group == first ? y0 % 64 : 0;
      const int high = group == last ? y1 - (last * 64) : 64;
      markedRows_[static_cast<std::size_t>(group)] |= wordMask({low, high});
    }
  }

  // Bits [x0, x1) of one word, 0 <= x0 < x1 <= 64.
  static std::uint64_t wordMask(ColumnRun bits) {
    const int count = bits.x1 - bits.x0;
    const std::uint64_t ones = count == 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << count) - 1u;
    return ones << bits.x0;
  }

  // Calls `visit(word index, mask)` for each word the run touches in rows [y0, y1), its masks made once; stops when
  // it returns true.
  template <typename Visit> static bool forEachWord(int y0, int y1, ColumnRun run, Visit visit) {
    if (run.x1 <= run.x0) {
      return false;
    }
    const int first = run.x0 / 64;
    const int last = (run.x1 - 1) / 64;
    const std::uint64_t firstMask = wordMask({run.x0 % 64, first == last ? run.x1 - first * 64 : 64});
    const std::uint64_t lastMask = wordMask({0, run.x1 - last * 64});
    for (int row = y0; row < y1; row++) {
      const std::size_t base = static_cast<std::size_t>(row) * kWordsPerRow;
      if (visit(base + static_cast<std::size_t>(first), firstMask)) {
        return true;
      }
      for (int word = first + 1; word <= last; word++) {
        if (visit(base + static_cast<std::size_t>(word), word == last ? lastMask : ~std::uint64_t{0})) {
          return true;
        }
      }
    }
    return false;
  }

  std::vector<std::uint64_t> words_;
  std::array<std::uint64_t, kVramHeight / 64> markedRows_{}; // rows that may hold a set bit
};

} // namespace psx::gpu
