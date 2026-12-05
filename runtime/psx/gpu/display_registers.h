// display_registers.h — the GP1 display registers (03, 05-08) and the display area they program.
#pragma once

#include "blob_codec.h"

#include <cstdint>

namespace psx::gpu {

// The television's scanout window: NTSC lines 16-255, PAL lines 20-307 of a field.
inline constexpr int kNtscWindowFirstLine = 16;
inline constexpr int kNtscWindowLines = 240;
inline constexpr int kPalWindowFirstLine = 20;
inline constexpr int kPalWindowLines = 288;

// The VRAM rectangle the display scans out, as GP1(05/07/08) programmed it.
struct DisplayArea {
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0; // GP1(07) range lines (x2 at 480-line interlace)
  // The scanout window's rows, 240 or 288 per field; the range sits windowTop rows below its top and the
  // window's other rows scan out black.
  int windowLines = 0;
  int windowTop = 0;
  bool depth24 = false;
  bool pal = false;     // GP1(08) video mode: 50 Hz fields
  bool enabled = false; // GP1(03) display enable: off scans out black
};

// GP1(08) display mode bits.
inline constexpr std::uint32_t kDisplayVertical480 = 0x04u;
inline constexpr std::uint32_t kDisplayPal = 0x08u;
inline constexpr std::uint32_t kDisplayDepth24 = 0x10u;
inline constexpr std::uint32_t kDisplayInterlaced = 0x20u;

// The values GP1(00) leaves.
struct DisplayRegisters {
  std::uint32_t mode = 0;           // GP1(08), 8 bits
  bool off = true;                  // GP1(03)
  std::uint32_t xStart = 0;         // GP1(05)
  std::uint32_t yStart = 0;         // GP1(05)
  std::uint32_t horizStart = 0x200; // GP1(06), dot clocks
  std::uint32_t horizEnd = 0xC00;
  std::uint32_t vertStart = 0x10; // GP1(07), scanlines
  std::uint32_t vertEnd = 0x100;

  [[nodiscard]] bool pal() const {
    return (mode & kDisplayPal) != 0;
  }
  [[nodiscard]] bool interlaced() const {
    return (mode & kDisplayInterlaced) != 0;
  }
  // 480-line interlace: each field reads every other VRAM row.
  [[nodiscard]] bool interlaced480() const {
    return (mode & (kDisplayInterlaced | kDisplayVertical480)) == (kDisplayInterlaced | kDisplayVertical480);
  }
  [[nodiscard]] DisplayArea area() const;
  void save(psx::platform::BlobWriter &out) const;
  void load(psx::platform::BlobReader &in);
};

} // namespace psx::gpu
