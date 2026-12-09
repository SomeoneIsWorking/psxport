// B0:0x51 Krom2RawAdd: the BIOS ROM's 16x16 Shift-JIS glyph bitmaps, for the full-width Latin, digit and colon
// codes a save's title frame holds. The ROM is not shipped, so the glyphs are drawn from a built-in 5x7 face.
#pragma once

#include <cstdint>

class Core;

namespace psx::hle {

// Kernel RAM the glyph is written to; the result is its address, or 0xFFFFFFFF when the code has no glyph.
inline constexpr uint32_t kKromGlyphBuffer = 0x8000E900u;

// `$v0` = address of 16 rows of one halfword each (pixel 0 is the low byte's bit 7, pixel 8 the high byte's).
void krom2RawAdd(Core &core, uint32_t shiftJisCode);

} // namespace psx::hle
