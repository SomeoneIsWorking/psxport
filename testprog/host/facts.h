// facts.h — the guest addresses the test program publishes in its own image, read once it is loaded.
#pragma once

#include <cstdint>

class Core;

namespace psx::testprog {

// testprog.c places the table right after its entry's three instructions.
inline constexpr std::uint32_t kFactsAddress = 0x8001000Cu;
inline constexpr std::uint32_t kFactsMagic = 0x54505350u;
inline constexpr std::uint16_t kOrderingTable = 0;

struct Facts {
  std::uint32_t vsync = 0;
  std::uint32_t orderingTables = 0; // two tables of `orderingTableLength` words, one per display buffer
  std::uint32_t orderingTableLength = 0;
  std::uint32_t cursor = 0;
  std::uint32_t sineQuarter = 0; // 17 Q12 halfwords
  std::uint32_t frameCounter = 0;
  std::uint32_t frameFields = 0;
  std::uint32_t scene = 0;
  std::uint32_t requestedScene = 0;
  std::uint32_t buffer = 0;
  std::uint32_t divideResults = 0; // LO, HI word pairs, one per kDivideCases entry
  std::uint32_t checkPixels = 0;   // the checked rect's halfwords as GPUREAD returned them
  std::uint32_t checkFrame = 0;    // the frame they were drawn in
  std::uint32_t checkRect = 0;     // x, y, width, height words of the rect read back
  std::uint32_t sceneStart = 0;    // the frame the scene shown began
  std::uint32_t frameField = 0;    // the field of its frame the guest's VSync call ends, 0 first

  // The table in `core`'s RAM; aborts when the loaded image is not the test program.
  static Facts read(Core &core);
};

} // namespace psx::testprog
