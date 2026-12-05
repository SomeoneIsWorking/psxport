#include "vram_mirror.h"

#include <algorithm>
#include <array>
#include <cstddef>

namespace psx::gpu {

namespace {

inline constexpr std::uint16_t kMaskBit = 0x8000u;
// gpu.c Command_FBCopy reads and writes this many pixels at a time.
inline constexpr int kCopyChunk = 128;

} // namespace

VramMirror::VramMirror() : pixels_(static_cast<std::size_t>(kVramWidth) * kVramHeight, 0) {}

void VramMirror::markRect(VramRect rect, bool on) {
  for (int row = 0; row < rect.height; ++row) {
    const int y = wrapY(rect.y + row);
    const int x0 = wrapX(rect.x);
    const int first = std::min(rect.width, kVramWidth - x0);
    const auto apply = [&](ColumnRun run) {
      if (on) {
        drawn_.mark(y, run);
      } else {
        drawn_.unmark(y, run);
      }
    };
    apply({x0, x0 + first});
    if (first < rect.width) {
      apply({0, std::min(rect.width - first, kVramWidth)});
    }
  }
}

void VramMirror::upload(const present::VramUpload &upload, std::span<const std::uint16_t> pixels) {
  const std::uint16_t set = upload.maskSet ? kMaskBit : 0u;
  std::size_t next = 0;
  for (int row = 0; row < upload.height; ++row) {
    for (int column = 0; column < upload.width && next < pixels.size(); ++column, ++next) {
      const int x = upload.x + column;
      const int y = upload.y + row;
      if (upload.maskCheck && drawnAt(x, y)) {
        // Whether it was written depends on a mask bit only a draw knows.
        continue;
      }
      std::uint16_t &pixel = at(x, y);
      if (!upload.maskCheck || (pixel & kMaskBit) == 0) {
        pixel = static_cast<std::uint16_t>(pixels[next] | set);
      }
      setDrawn(x, y, false);
    }
  }
}

void VramMirror::interrupted(const present::VramUpload &upload) {
  markRect({upload.x, upload.y, upload.width, upload.height}, true);
}

void VramMirror::fill(const present::VramFill &fill) {
  for (int row = 0; row < fill.height; ++row) {
    const int y = wrapY(fill.y + row);
    if (fill.skipRowParity >= 0 && y % 2 == fill.skipRowParity) {
      continue;
    }
    for (int column = 0; column < fill.width; ++column) {
      at(fill.x + column, y) = fill.value;
    }
    markRect({fill.x, y, fill.width, 1}, false);
  }
}

void VramMirror::copy(const present::VramCopy &copy) {
  const std::uint16_t set = copy.maskSet ? kMaskBit : 0u;
  std::array<std::uint16_t, kCopyChunk> chunk{};
  std::array<bool, kCopyChunk> chunkDrawn{};
  for (int row = 0; row < copy.height; ++row) {
    for (int x = 0; x < copy.width; x += kCopyChunk) {
      const int count = std::min(copy.width - x, kCopyChunk);
      for (int i = 0; i < count; ++i) {
        chunk[static_cast<std::size_t>(i)] = at(copy.srcX + x + i, copy.srcY + row);
        chunkDrawn[static_cast<std::size_t>(i)] = drawnAt(copy.srcX + x + i, copy.srcY + row);
      }
      for (int i = 0; i < count; ++i) {
        const int dx = copy.dstX + x + i;
        const int dy = copy.dstY + row;
        if (copy.maskCheck && drawnAt(dx, dy)) {
          continue;
        }
        std::uint16_t &pixel = at(dx, dy);
        if (!copy.maskCheck || (pixel & kMaskBit) == 0) {
          pixel = static_cast<std::uint16_t>(chunk[static_cast<std::size_t>(i)] | set);
          setDrawn(dx, dy, chunkDrawn[static_cast<std::size_t>(i)]);
        }
      }
    }
  }
}

void VramMirror::drew(RecordRect rect) {
  const int x0 = std::max(rect.x0, 0);
  const int y0 = std::max(rect.y0, 0);
  const int x1 = std::min(rect.x1, kVramWidth);
  const int y1 = std::min(rect.y1, kVramHeight);
  if (x0 >= x1) {
    return;
  }
  for (int y = y0; y < y1; ++y) {
    drawn_.mark(y, {x0, x1});
  }
}

void VramMirror::seed(std::span<const std::uint16_t> all) {
  std::copy_n(all.begin(), pixels_.size(), pixels_.begin());
  drawn_.clear();
}

bool VramMirror::anyDrawn(VramRect rect) const {
  for (int row = 0; row < rect.height; ++row) {
    for (int column = 0; column < rect.width; ++column) {
      if (drawnAt(rect.x + column, rect.y + row)) {
        return true;
      }
    }
  }
  return false;
}

void VramMirror::read(VramRect rect, std::span<std::uint16_t> out) const {
  std::size_t next = 0;
  for (int row = 0; row < rect.height; ++row) {
    for (int column = 0; column < rect.width; ++column, ++next) {
      out[next] = pixelAt(rect.x + column, rect.y + row);
    }
  }
}

} // namespace psx::gpu
