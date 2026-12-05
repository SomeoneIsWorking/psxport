#include "checked_scenes.h"

#include "vram_pixel.h"

#include <algorithm>
#include <array>
#include <span>

namespace psx::testprog {
namespace {

// testprog.c BENCH_TEXTURE_X: the 4-bit benchmark texture's page.
inline constexpr int kBenchTextureX = 640;
inline constexpr std::uint16_t kMaskBit = 0x8000u;

std::uint16_t vram555(std::uint32_t red, std::uint32_t green, std::uint32_t blue) {
  return psx::gpu::toVram555(
      static_cast<int>(red & 0xFFu), static_cast<int>(green & 0xFFu), static_cast<int>(blue & 0xFFu));
}

// A GP0 command word's 24-bit colour.
std::uint16_t commandColour(std::uint32_t word) {
  return vram555(word, word >> 8u, word >> 16u);
}

// One untextured rectangle in rect coordinates, drawn under GP0(E6) `mask` (bit 0 set, bit 1 check).
struct Fill {
  int x;
  int y;
  int width;
  int height;
  std::uint32_t colour;
  std::uint32_t mask = 0;
};

// The fills composited in order at (column, row); nullopt where none covers it.
std::optional<std::uint16_t> composite(std::span<const Fill> fills, RectPixel at) {
  std::optional<std::uint16_t> pixel;
  for (const Fill &fill : fills) {
    if (at.column < fill.x || at.column >= fill.x + fill.width || at.row < fill.y || at.row >= fill.y + fill.height) {
      continue;
    }
    if ((fill.mask & 2u) != 0 && pixel && (*pixel & kMaskBit) != 0) {
      continue;
    }
    pixel = static_cast<std::uint16_t>(commandColour(fill.colour) | ((fill.mask & 1u) != 0 ? kMaskBit : 0u));
  }
  return pixel;
}

// testprog.c pattern() at the rect's origin, frame `frame`; nullopt outside its 32x32.
std::optional<std::uint16_t> patternPixel(std::uint32_t frame, RectPixel pixel) {
  const int innerX = 4 + static_cast<int>(frame % 8u);
  const std::array<Fill, 2> fills{{
      {0, 0, 32, 32, ((frame * 7u) & 0xFFu) | 0x204000u},
      {innerX, 8, 16, 12, (((frame * 13u) & 0xFFu) << 8u) | 0x0000E0u},
  }};
  return composite(fills, pixel);
}

// The pattern at the rect's origin and a copy of it 64 to the right (a raw 15-bit sprite of it, or GP0 80).
std::optional<std::uint16_t> copiedPattern(CheckedFrame at, RectPixel pixel, const psx::gpu::DeviceVram &) {
  const auto [column, row] = pixel;
  return column < 64 ? patternPixel(at.frame, pixel) : patternPixel(at.frame, {column - 64, row});
}

// Sixteen dots, then a 4-bit sprite of the uploaded benchmark texture through them.
std::optional<std::uint16_t> clutDrawn(CheckedFrame at, RectPixel pixel, const psx::gpu::DeviceVram &vram) {
  const auto [column, row] = pixel;
  const auto dot = [frame = at.frame](int i) {
    const auto index = static_cast<std::uint32_t>(i);
    return vram555(255u - (index * 16u), (index * 5u) + frame, index * 16u);
  };
  if (row == 0 && column < 16) {
    return dot(column);
  }
  if (column < 64 || column >= 96) {
    return std::nullopt;
  }
  const psx::gpu::TexPage page{kBenchTextureX, 0, 0, psx::gpu::TexDepth::Indexed4};
  std::array<std::uint16_t, 1> word{};
  const int index = psx::gpu::fetchIndex(
      [&](psx::gpu::VramPoint point) {
        vram.read({point.x, point.y, 1, 1}, word);
        return word[0];
      },
      page,
      column - 64,
      row);
  return dot(index);
}

// testprog.c read_drawn_draw: a backing tile, a dot, an 8x8, a 16x16, a flat quad and a moving tile.
std::optional<std::uint16_t> readDrawn(CheckedFrame at, RectPixel pixel, const psx::gpu::DeviceVram &) {
  const std::uint32_t f = at.frame;
  const std::array<Fill, 6> fills{{
      {0, 0, 95, 31, ((f * 3u) & 0xFFu) | 0x306000u},
      {1, 1, 1, 1, (((f * 9u) & 0xFFu) << 16u) | 0xF0F0u},
      {4, 4, 8, 8, 0xF000u | ((f * 5u) & 0xFFu)},
      {16, 8, 16, 16, 0x800000u | (((f * 11u) & 0xFFu) << 8u)},
      {40, 2, 30, 20, (((f * 17u) & 0xFFu) << 16u) | 0x00C0u},
      {72 + static_cast<int>(f % 8u), 10, 12, 14, 0x20E0E0u ^ ((f & 0xFu) << 4u)},
  }};
  return composite(fills, pixel);
}

// testprog.c mask_draw.
std::optional<std::uint16_t> maskDrawn(CheckedFrame at, RectPixel pixel, const psx::gpu::DeviceVram &) {
  const std::uint32_t f = at.frame;
  const std::array<Fill, 6> fills{{
      {0, 0, 96, 32, 0x102030u, 0},
      {0, 0, 32, 32, ((f * 3u) & 0xFFu) | 0xC00000u, 1},
      {16, 0, 32, 32, (((f * 5u) & 0xFFu) << 8u) | 0x000080u, 0},
      {0, 0, 64, 32, (((f * 7u) & 0xFFu) << 16u) | 0x00F000u, 2},
      {56, 0, 40, 16, ((f * 11u) & 0xFFu) | 0x8000F0u, 3},
      {48, 0, 48, 32, (((f * 13u) & 0xFFu) << 8u) | 0xE00000u, 2},
  }};
  return composite(fills, pixel);
}

// A semi-transparent pixel's foreground over the background it lands on.
struct SemiPair {
  psx::gpu::VramPixel back;
  psx::gpu::VramPixel front;
};

// The pair blended in semi-transparency mode `mode`, channel by channel on the 5-bit values.
std::uint16_t blend(std::uint32_t mode, SemiPair pair) {
  const auto channel = [mode](int back, int front) {
    switch (mode) {
    case 0:
      return (back + front) / 2;
    case 1:
      return std::min(31, back + front);
    case 2:
      return std::max(0, back - front);
    default:
      return std::min(31, back + (front / 4));
    }
  };
  const auto red = static_cast<std::uint32_t>(channel(pair.back.red, pair.front.red));
  const auto green = static_cast<std::uint32_t>(channel(pair.back.green, pair.front.green));
  const auto blue = static_cast<std::uint32_t>(channel(pair.back.blue, pair.front.blue));
  return static_cast<std::uint16_t>(red | (green << 5u) | (blue << 10u));
}

// testprog.c semi_draw: 24 columns per mode, four stripes under two semi-transparent halves.
std::optional<std::uint16_t> semiDrawn(CheckedFrame at, RectPixel pixel, const psx::gpu::DeviceVram &) {
  const auto [column, row] = pixel;
  const std::uint32_t f = at.frame;
  const auto mode = static_cast<std::uint32_t>(column / 24);
  const auto stripe = static_cast<std::uint32_t>(row / 8);
  const auto half = static_cast<std::uint32_t>((column % 24) / 12);
  const psx::gpu::VramPixel back = psx::gpu::decodeVramPixel(
      vram555((stripe * 80u) + (f * 3u), 255u - (stripe * 70u) - (f * 5u), (stripe * 40u) + (f * 9u) + 100u));
  const psx::gpu::VramPixel front = psx::gpu::decodeVramPixel(vram555((half * 140u) + (mode * 30u) + (f * 7u),
                                                                      (half * 90u) + 200u + (f * 2u),
                                                                      (half * 60u) + (mode * 50u) + (f * 13u)));
  return blend(mode, {back, front});
}

// testprog.c upload_mid_draw's uploaded texel at (column, row), never 0 so the raw sprite draws every one.
std::uint16_t uploadedTexel(std::uint32_t frame, RectPixel pixel) {
  const auto c = static_cast<std::uint32_t>(pixel.column);
  const auto r = static_cast<std::uint32_t>(pixel.row);
  return static_cast<std::uint16_t>((1u + ((c + frame) % 31u)) | ((((r * 2u) + frame) & 31u) << 5u) |
                                    (((c ^ r) & 31u) << 10u));
}

// testprog.c upload_mid_draw: a tile, the upload over its left 32, a sprite of the upload, a tile over part of it.
std::optional<std::uint16_t> uploadMid(CheckedFrame at, RectPixel pixel, const psx::gpu::DeviceVram &) {
  const auto [column, row] = pixel;
  const std::uint32_t f = at.frame;
  if (column >= 16 && column < 48 && row >= 8 && row < 24) {
    return commandColour((((f * 7u) & 0xFFu) << 16u) | 0x00E020u);
  }
  if (column < 32) {
    return uploadedTexel(f, pixel);
  }
  if (column >= 64) {
    return uploadedTexel(f, {column - 64, row});
  }
  return commandColour((((f * 3u) & 0xFFu) << 8u) | 0x400040u);
}

// testprog.c state_cell_draw: cell k holds the newest frame f with (f - start) % 96 == k.
std::optional<std::uint16_t> stateCells(CheckedFrame at, RectPixel pixel, const psx::gpu::DeviceVram &) {
  const auto [column, row] = pixel;
  const auto cell = static_cast<std::uint32_t>(((row / 4) * 24) + (column / 4));
  const std::uint32_t elapsed = at.frame - at.sceneStart;
  if (elapsed < cell) {
    return std::nullopt;
  }
  const std::uint32_t f = at.frame - ((elapsed - cell) % 96u);
  return commandColour(((f * 5u) & 0xFFu) | (((f * 3u) & 0xFFu) << 8u) | (((255u - f) & 0xFFu) << 16u));
}

using Expected = std::optional<std::uint16_t> (*)(CheckedFrame, RectPixel, const psx::gpu::DeviceVram &);

struct CheckedScene {
  std::string_view name;
  Expected expected;
};

inline constexpr std::array<CheckedScene, 8> kCheckedScenes{{
    {"feedback", &copiedPattern},
    {"copy-drawn", &copiedPattern},
    {"clut-drawn", &clutDrawn},
    {"read-drawn", &readDrawn},
    {"mask", &maskDrawn},
    {"semi", &semiDrawn},
    {"upload-mid", &uploadMid},
    {"state", &stateCells},
}};

const CheckedScene *find(std::string_view scene) {
  const auto *found = std::ranges::find(kCheckedScenes, scene, &CheckedScene::name);
  return found == kCheckedScenes.end() ? nullptr : found;
}

} // namespace

bool isCheckedScene(std::string_view scene) {
  return find(scene) != nullptr;
}

std::optional<std::uint16_t>
expectedPixel(std::string_view scene, CheckedFrame at, RectPixel pixel, const psx::gpu::DeviceVram &vram) {
  const CheckedScene *found = find(scene);
  return found != nullptr ? found->expected(at, pixel, vram) : std::nullopt;
}

} // namespace psx::testprog
