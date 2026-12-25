#include "vram_mirror.h"

#include <algorithm>
#include <array>
#include <cstddef>

namespace psx::gpu {

namespace {

inline constexpr std::uint16_t kMaskBit = 0x8000u;
// A VRAM copy reads a run of this many pixels, then writes it, so an overlapping copy sees its own earlier runs (as
// the oracle does).
inline constexpr int kCopyChunk = 128;
// Pixels of the largest sprite drawn here: a few rows of CLUTs, never a picture.
inline constexpr int kLargestSprite = 4096;

// psx-spx GPU "Texture Blending": each 5-bit texel channel times the colour / 128, at most 31; bit 15 stays.
std::uint16_t modulated(std::uint16_t texel, const present::RecordVertex &colour) {
  const auto channel = [texel](int shift, unsigned by) {
    return std::min(((static_cast<unsigned>(texel) >> shift) & 0x1Fu) * by >> 7u, 0x1Fu) << shift;
  };
  return static_cast<std::uint16_t>((texel & kMaskBit) | channel(0, colour.r) | channel(5, colour.g) |
                                    channel(10, colour.b));
}

} // namespace

VramMirror::VramMirror() : pixels_(static_cast<std::size_t>(kVramWidth) * kVramHeight, 0) {}

void VramMirror::clearRect(VramRect rect) {
  for (int row = 0; row < rect.height; ++row) {
    const int y = wrapY(rect.y + row);
    const int x0 = wrapX(rect.x);
    const int first = std::min(rect.width, kVramWidth - x0);
    const auto apply = [&](ColumnRun run) {
      drawn_.unmark(y, run);
      pending_.unmark(y, run);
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
      setDrawn(x, y, false, false);
    }
  }
}

void VramMirror::fill(const present::VramFill &fill) {
  for (int row = 0; row < fill.height; ++row) {
    const int y = wrapY(fill.y + row);
    for (int column = 0; column < fill.width; ++column) {
      at(fill.x + column, y) = fill.value;
    }
    clearRect({fill.x, y, fill.width, 1});
  }
}

void VramMirror::copy(const present::VramCopy &copy) {
  const std::uint16_t set = copy.maskSet ? kMaskBit : 0u;
  std::array<std::uint16_t, kCopyChunk> chunk{};
  std::array<bool, kCopyChunk> chunkDrawn{};
  std::array<bool, kCopyChunk> chunkPending{};
  for (int row = 0; row < copy.height; ++row) {
    for (int x = 0; x < copy.width; x += kCopyChunk) {
      const int count = std::min(copy.width - x, kCopyChunk);
      for (int i = 0; i < count; ++i) {
        chunk[static_cast<std::size_t>(i)] = at(copy.srcX + x + i, copy.srcY + row);
        chunkDrawn[static_cast<std::size_t>(i)] = drawnAt(copy.srcX + x + i, copy.srcY + row);
        chunkPending[static_cast<std::size_t>(i)] = pendingAt(copy.srcX + x + i, copy.srcY + row);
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
          setDrawn(dx, dy, chunkDrawn[static_cast<std::size_t>(i)], chunkPending[static_cast<std::size_t>(i)]);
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
  VramBitmap::mark(drawn_, pending_, y0, y1, {x0, x1});
}

void VramMirror::drew(const present::DrawPrimitive &primitive) {
  const RecordRect rect = drawBounds(primitive);
  if (!drawSprite(primitive, rect)) {
    drew(rect);
  }
}

bool VramMirror::drawSprite(const present::DrawPrimitive &primitive, const RecordRect &rect) {
  const present::RecordDrawState &state = primitive.state;
  if (primitive.kind != present::PrimitiveKind::Sprite || !primitive.textured || primitive.semiTransparent ||
      primitive.marginsOnly || primitive.flipX || primitive.flipY || primitive.outlineFont || state.texMode < 2 ||
      state.maskCheck || state.areaEdge != 0 || state.windowMaskX != 0 || state.windowMaskY != 0 ||
      primitive.width * primitive.height > kLargestSprite || rect.x0 >= rect.x1) {
    return false;
  }
  const present::RecordVertex &origin = primitive.vertices[0];
  const RecordRect texels{state.texPageX + origin.u,
                          state.texPageY + origin.v,
                          state.texPageX + origin.u + primitive.width,
                          state.texPageY + origin.v + primitive.height};
  if (origin.u + primitive.width > 256 || origin.v + primitive.height > 256 || texels.x1 > kVramWidth ||
      texels.y1 > kVramHeight || rectsOverlap(texels, rect) ||
      anyDrawn({texels.x0, texels.y0, primitive.width, primitive.height})) {
    return false;
  }
  const std::uint16_t set = state.maskSet ? kMaskBit : 0u;
  for (int y = rect.y0; y < rect.y1; ++y) {
    for (int x = rect.x0; x < rect.x1; ++x) {
      const std::uint16_t texel = at(texels.x0 + x - origin.x, texels.y0 + y - origin.y);
      if (texel == 0u) {
        continue;
      }
      at(x, y) = static_cast<std::uint16_t>((primitive.modulate ? modulated(texel, origin) : texel) | set);
      setDrawn(x, y, false, false);
    }
  }
  return true;
}

void VramMirror::sealed() {
  pending_.clear();
}

void VramMirror::resolved(VramRect rect, std::span<const std::uint16_t> pixels) {
  std::size_t next = 0;
  for (int row = 0; row < rect.height; ++row) {
    for (int column = 0; column < rect.width; ++column, ++next) {
      const int x = rect.x + column;
      const int y = rect.y + row;
      if (drawnAt(x, y)) {
        at(x, y) = pixels[next];
        setDrawn(x, y, false, false);
      }
    }
  }
}

void VramMirror::seed(std::span<const std::uint16_t> all) {
  std::copy_n(all.begin(), pixels_.size(), pixels_.begin());
  drawn_.clear();
  pending_.clear();
}

bool VramMirror::anyPending(VramRect rect) const {
  for (int row = 0; row < rect.height; ++row) {
    for (int column = 0; column < rect.width; ++column) {
      if (pendingAt(rect.x + column, rect.y + row)) {
        return true;
      }
    }
  }
  return false;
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

void VramMirror::read(VramRect rect, std::span<std::uint16_t> out) {
  std::size_t next = 0;
  for (int row = 0; row < rect.height; ++row) {
    for (int column = 0; column < rect.width; ++column, ++next) {
      out[next] = pixelAt(rect.x + column, rect.y + row);
    }
  }
}

} // namespace psx::gpu
