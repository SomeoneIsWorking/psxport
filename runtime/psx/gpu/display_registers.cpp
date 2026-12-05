// display_registers.cpp — the display area GP1(03, 05-08) program, and their state.
#include "display_registers.h"

#include "gpu_display_mode.h"

#include <algorithm>

namespace psx::gpu {

DisplayArea DisplayRegisters::area() const {
  DisplayArea area;
  area.x = static_cast<int>(xStart);
  area.y = static_cast<int>(yStart);
  area.width = displayWidthFromMode(mode);
  const int lines = static_cast<int>(vertEnd) - static_cast<int>(vertStart);
  const int rowsPerLine = interlaced480() ? 2 : 1;
  area.height = std::max(lines, 0) * rowsPerLine;
  area.depth24 = (mode & kDisplayDepth24) != 0;
  area.pal = pal();
  area.windowLines = (area.pal ? kPalWindowLines : kNtscWindowLines) * rowsPerLine;
  area.windowTop =
      (static_cast<int>(vertStart) - (area.pal ? kPalWindowFirstLine : kNtscWindowFirstLine)) * rowsPerLine;
  area.enabled = !off;
  return area;
}

void DisplayRegisters::save(psx::platform::BlobWriter &out) const {
  out.u32(mode);
  out.boolean(off);
  for (const std::uint32_t value : {xStart, yStart, horizStart, horizEnd, vertStart, vertEnd}) {
    out.u32(value);
  }
}

void DisplayRegisters::load(psx::platform::BlobReader &in) {
  mode = in.u32();
  off = in.boolean();
  for (std::uint32_t *value : {&xStart, &yStart, &horizStart, &horizEnd, &vertStart, &vertEnd}) {
    *value = in.u32();
  }
}

} // namespace psx::gpu
