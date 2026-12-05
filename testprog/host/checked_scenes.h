// checked_scenes.h — what each checked scene of testprog.c drew, worked out from its words: vramcheck's known answers.
#pragma once

#include "device_vram.h"

#include <cstdint>
#include <optional>
#include <string_view>

namespace psx::testprog {

// The frame a checked scene read its rect back in, and the frame its scene began.
struct CheckedFrame {
  std::uint32_t frame = 0;
  std::uint32_t sceneStart = 0;
};

// A pixel of the rect read back, from its top-left.
struct RectPixel {
  int column = 0;
  int row = 0;
};

// Whether `scene` reads its rect back for vramcheck.
bool isCheckedScene(std::string_view scene);

// What `scene` drew at `pixel` of the rect it read back; nullopt where it drew nothing.
std::optional<std::uint16_t>
expectedPixel(std::string_view scene, CheckedFrame at, RectPixel pixel, const psx::gpu::DeviceVram &vram);

} // namespace psx::testprog
