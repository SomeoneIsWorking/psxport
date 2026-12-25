#include "resolved_vram.h"

#include <lucent/log.h>

#include <algorithm>
#include <utility>

namespace psx::gpu {

std::span<const std::uint16_t> ResolvedVram::settled(VramRect rect) {
  resolve(rect);
  return mirror_.pixels();
}

void ResolvedVram::read(VramRect rect, std::span<std::uint16_t> out) {
  resolve(rect);
  mirror_.read(rect, out);
}

void ResolvedVram::resolve(VramRect rect) {
  const int width = std::min(rect.width, kVramWidth);
  const int height = std::min(rect.height, kVramHeight);
  const int x = static_cast<int>(static_cast<unsigned>(rect.x) & (kVramWidth - 1u));
  const int y = static_cast<int>(static_cast<unsigned>(rect.y) & (kVramHeight - 1u));
  const int left = std::min(width, kVramWidth - x);
  const int top = std::min(height, kVramHeight - y);
  resolvePiece({x, y, left, top});
  resolvePiece({0, y, width - left, top});
  resolvePiece({x, 0, left, height - top});
  resolvePiece({0, 0, width - left, height - top});
}

void ResolvedVram::resolvePiece(VramRect rect) {
  if (rect.width <= 0 || rect.height <= 0 || !mirror_.anyDrawn(rect)) {
    return;
  }
  lucent::debug("vram", "{}x{} at {},{} resolved from the image", rect.width, rect.height, rect.x, rect.y);
  resolving_.resize(static_cast<std::size_t>(rect.width) * static_cast<std::size_t>(rect.height));
  if (drawn_ == nullptr ||
      !drawn_->resolve(rect, mirror_.anyPending(rect) ? &tap_.inProgress() : nullptr, resolving_)) {
    if (!std::exchange(told_, true)) {
      lucent::error("vram",
                    "{}x{} at {},{}: the image did not answer for drawn pixels; older ones are read",
                    rect.width,
                    rect.height,
                    rect.x,
                    rect.y);
    }
    return;
  }
  mirror_.resolved(rect, resolving_);
}

} // namespace psx::gpu
