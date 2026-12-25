// drawn_pixels.h — interface gpu::DrawnPixels: what holds the pixels draws wrote, read back at native scale.
#pragma once

#include "frame_record.h"
#include "vram_rect.h"

#include <cstdint>
#include <span>

namespace psx::gpu {

// Draws reach only the host image, so their pixels come back from it. Implemented by the presentation, which owns
// the image; the device holds it through this so `gpu/` never sees `render/`.
class DrawnPixels {
public:
  // `rect` (inside VRAM, not wrapping) as the image holds it after the last sealed record, with `inProgress` (the
  // record being built, when it drew into `rect`) drawn over it, row-major into `out`. False, with `out` untouched,
  // when the image cannot answer now.
  virtual bool resolve(VramRect rect, const present::FrameRecord *inProgress, std::span<std::uint16_t> out) = 0;

protected:
  DrawnPixels() = default;
  ~DrawnPixels() = default;
  DrawnPixels(const DrawnPixels &) = default;
  DrawnPixels &operator=(const DrawnPixels &) = default;
  DrawnPixels(DrawnPixels &&) = default;
  DrawnPixels &operator=(DrawnPixels &&) = default;
};

} // namespace psx::gpu
