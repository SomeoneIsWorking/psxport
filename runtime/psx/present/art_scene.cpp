#include "art_scene.h"

#include "vram_pixel.h"

#include <lucent/log.h>

#include <algorithm>
#include <cstddef>
#include <vector>

namespace psx::present {
namespace {

bool overlaps(const gpu::VramRect &a, const gpu::VramRect &b) {
  return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height;
}

bool insideVram(const gpu::VramRect &rect) {
  return rect.x >= 0 && rect.y >= 0 && rect.width > 0 && rect.height > 0 && rect.x + rect.width <= gpu::kVramWidth &&
         rect.y + rect.height <= gpu::kVramHeight;
}

} // namespace

std::optional<ArtImage> drawArt(const ArtScene &scene) {
  const gpu::VramRect &canvas = scene.canvas;
  if (!insideVram(canvas)) {
    lucent::error("art", "canvas {}x{} at {},{} is outside VRAM", canvas.width, canvas.height, canvas.x, canvas.y);
    return std::nullopt;
  }
  std::vector<std::uint16_t> vram(static_cast<std::size_t>(gpu::kVramWidth) * gpu::kVramHeight, 0);
  for (const ArtUpload &upload : scene.uploads) {
    if (!insideVram(upload.rect) || overlaps(upload.rect, canvas) ||
        upload.words.size() != static_cast<std::size_t>(upload.rect.width) * upload.rect.height) {
      lucent::error("art",
                    "upload {}x{} at {},{} ({} words) is outside VRAM, over the canvas or the wrong size",
                    upload.rect.width,
                    upload.rect.height,
                    upload.rect.x,
                    upload.rect.y,
                    upload.words.size());
      return std::nullopt;
    }
    for (int row = 0; row < upload.rect.height; ++row) {
      std::copy_n(upload.words.begin() + (static_cast<std::ptrdiff_t>(row) * upload.rect.width),
                  upload.rect.width,
                  vram.begin() + (static_cast<std::ptrdiff_t>(upload.rect.y + row) * gpu::kVramWidth) + upload.rect.x);
    }
  }
  ArtImage image{canvas.width,
                 canvas.height,
                 std::vector<std::uint8_t>(static_cast<std::size_t>(canvas.width) * canvas.height * 4, 0),
                 scene.pixelAspect};
  bool written = false;
  // A raw textured sprite (psx-spx GP0(65h)) at the canvas origin, clipped to the canvas: u and v wrap at 256 and
  // texel 0 writes nothing. The texels come from the uploads, which the canvas overlaps none of.
  for (const ArtSprite &sprite : scene.sprites) {
    const gpu::TexPage page = gpu::decodeTexPage(sprite.texPage);
    const gpu::VramPoint clut = gpu::decodeClut(sprite.clut);
    for (int dy = 0; dy < sprite.height; ++dy) {
      const int row = sprite.y + dy;
      if (row < 0 || row >= canvas.height) {
        continue;
      }
      for (int dx = 0; dx < sprite.width; ++dx) {
        const int column = sprite.x + dx;
        if (column < 0 || column >= canvas.width) {
          continue;
        }
        const std::uint16_t texel = gpu::sampleTexel(vram, page, clut, (sprite.u + dx) & 0xFF, (sprite.v + dy) & 0xFF);
        if (texel == 0) {
          continue;
        }
        const gpu::VramPixel pixel = gpu::decodeVramPixel(texel);
        written = true;
        std::uint8_t *out = &image.rgba[((static_cast<std::size_t>(row) * canvas.width) + column) * 4];
        out[0] = static_cast<std::uint8_t>(gpu::scale5to8(pixel.red));
        out[1] = static_cast<std::uint8_t>(gpu::scale5to8(pixel.green));
        out[2] = static_cast<std::uint8_t>(gpu::scale5to8(pixel.blue));
        out[3] = 255;
      }
    }
  }
  if (!written) {
    lucent::error("art", "{} sprite(s) wrote no pixel", scene.sprites.size());
    return std::nullopt;
  }
  return image;
}

} // namespace psx::present
