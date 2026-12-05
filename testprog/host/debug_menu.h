// debug_menu.h — the test program's debug menu: one verb per scene, and the scene as the journal's screen.
#pragma once

#include "title_debug_menu.h"

#include <array>
#include <cstdint>
#include <string_view>

namespace psx::testprog {

inline constexpr std::array<std::string_view, 11> kSceneNames{"turning-square",
                                                              "drifter",
                                                              "mmio-port",
                                                              "block-dma-port",
                                                              "reused-slot",
                                                              "overwritten-square",
                                                              "looping-ot",
                                                              "bench-field",
                                                              "feedback",
                                                              "copy-drawn",
                                                              "clut-drawn"};

// What each checked scene draws off screen and reads back (testprog.c CHECK_WIDTH x CHECK_HEIGHT): x, y, width,
// height in VRAM.
struct CheckRect {
  std::string_view scene;
  int x;
  int y;
  int width;
  int height;
};

// testprog.c BENCH_TEXTURE_X: the 4-bit benchmark texture's page.
inline constexpr int kBenchTextureX = 640;

inline constexpr std::array<CheckRect, 3> kCheckRects{{
    {"feedback", 512, 256, 96, 32},
    {"copy-drawn", 512, 320, 96, 32},
    {"clut-drawn", 512, 400, 96, 32},
}};

struct DivideCase {
  std::string_view name;
  std::uint32_t lo;
  std::uint32_t hi;
};

// The guest's divide_cases in order, with the LO and HI each leaves. Bare cases are the R3000A's; on an
// R3000A the guarded ones take break 7/6, which psxport logs and resumes past, so these are the results.
inline constexpr std::array<DivideCase, 7> kDivideCases{{
    {"divu-guarded 0x2D6FFC/0", 0xFFFFFFFFu, 0x002D6FFCu},
    {"div-guarded 5/0", 0xFFFFFFFFu, 5u},
    {"div-guarded -5/0", 1u, 0xFFFFFFFBu},
    {"div-guarded INT_MIN/-1", 0x80000000u, 0u},
    {"div 7/-2", 0xFFFFFFFDu, 1u},
    {"divu 7/0", 0xFFFFFFFFu, 7u},
    {"div INT_MIN/-1", 0x80000000u, 0u},
}};

class DebugMenu final : public psx::game::TitleDebugMenu {
public:
  DebugMenu();

  // The program is built from testprog/guest/testprog.c; rows cite that source, not a decompilation.
  std::optional<psx::game::DecompImage> decompImage(Core &, std::string_view, bool) const override {
    return std::nullopt;
  }
};

} // namespace psx::testprog
