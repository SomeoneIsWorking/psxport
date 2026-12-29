// art_raster.h — the shaded triangles of an ArtScene drawn into its picture, at any size, from the scene's VRAM.
#pragma once

#include "art_scene.h"

#include <cstdint>
#include <span>

namespace psx::present {

class ArtRaster {
public:
  // `picture` pixels per canvas pixel: `scaleX` across, `scaleY` down. `vram` and `picture` outlive this.
  ArtRaster(std::span<const std::uint16_t> vram, ArtImage &picture, float scaleX, float scaleY)
      : vram_(vram), picture_(picture), scaleX_(scaleX), scaleY_(scaleY) {}

  // Whether it wrote a pixel.
  bool draw(const ArtTriangle &triangle);

private:
  std::span<const std::uint16_t> vram_;
  ArtImage &picture_;
  float scaleX_;
  float scaleY_;
};

} // namespace psx::present
