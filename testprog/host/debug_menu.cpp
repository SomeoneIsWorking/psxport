#include "debug_menu.h"

#include "core.h"
#include "gpu_device.h"
#include "runtime.h"

#include "vram_pixel.h"

#include <algorithm>
#include <array>
#include <lucent/log.h>
#include <optional>

namespace psx::testprog {
namespace {

std::uint16_t vram555(std::uint32_t red, std::uint32_t green, std::uint32_t blue) {
  return psx::gpu::toVram555(
      static_cast<int>(red & 0xFFu), static_cast<int>(green & 0xFFu), static_cast<int>(blue & 0xFFu));
}

// testprog.c pattern() at the rect's origin, frame `frame`; nullopt outside its 32x32.
std::optional<std::uint16_t> patternPixel(std::uint32_t frame, int column, int row) {
  if (column < 0 || column >= 32 || row < 0 || row >= 32) {
    return std::nullopt;
  }
  const int innerX = 4 + static_cast<int>(frame % 8u);
  if (column >= innerX && column < innerX + 16 && row >= 8 && row < 20) {
    return vram555(0xE0u, frame * 13u, 0u);
  }
  return vram555(frame * 7u, 0x40u, 0x20u);
}

// What the checked scene drew at (column, row) of its rect in frame `frame`; nullopt where it drew nothing.
std::optional<std::uint16_t>
expectedPixel(const CheckRect &rect, std::uint32_t frame, int column, int row, const psx::gpu::DeviceVram &vram) {
  if (rect.scene != "clut-drawn") {
    // The pattern at the rect's origin, and a copy of it 64 to the right (a raw 15-bit sprite of it, or GP0 80).
    return column < 64 ? patternPixel(frame, column, row) : patternPixel(frame, column - 64, row);
  }
  // Sixteen dots, then a 4-bit sprite of the uploaded benchmark texture through them.
  const auto dot = [frame](int i) {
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
      [&](psx::gpu::VramPoint at) {
        vram.read({at.x, at.y, 1, 1}, word);
        return word[0];
      },
      page,
      column - 64,
      row);
  return dot(index);
}

} // namespace

using psx::game::DebugCall;
using psx::game::DebugNames;
using psx::game::DebugParam;

DebugMenu::DebugMenu() {
  screen(
      [](Core &core) {
        return std::uint64_t{core.mem_r32(session(core).facts.scene)};
      },
      [](Core &, std::uint64_t key) {
        return key < kSceneNames.size() ? lucent::format("planted {}", kSceneNames[key]) : std::string();
      });
  section("Scenes");
  verb({
      .name = "planted",
      .summary = "Show one planted scene",
      .params = {DebugParam::word("scene", DebugNames::of(std::span<const std::string_view>(kSceneNames)))},
      .run =
          [](const DebugCall &call) {
            const auto scene = static_cast<std::uint32_t>(call.values.value(0));
            call.core.mem_w32(session(call.core).facts.requestedScene, scene);
            call.reply = lucent::format("ok: scene {} from the next frame", kSceneNames[scene]);
          },
  });
  section("GPU");
  verb({
      .name = "vramcheck",
      .summary = "The checked scene's rect as the guest read it back (GPUREAD) against what it drew",
      .run =
          [](const DebugCall &call) {
            const Facts &facts = session(call.core).facts;
            const std::uint32_t scene = call.core.mem_r32(facts.scene);
            const auto found = std::ranges::find_if(kCheckRects, [&](const CheckRect &rect) {
              return scene < kSceneNames.size() && rect.scene == kSceneNames[scene];
            });
            if (found == kCheckRects.end()) {
              call.reply = "error: the scene shown is not a checked scene";
              return;
            }
            const std::uint32_t frame = call.core.mem_r32(facts.checkFrame);
            const psx::gpu::DeviceVram vram = call.core.gpuDevice().vram();
            int wrong = 0;
            int checked = 0;
            std::string first;
            for (int row = 0; row < found->height; ++row) {
              for (int column = 0; column < found->width; ++column) {
                const std::optional<std::uint16_t> expected = expectedPixel(*found, frame, column, row, vram);
                if (!expected) {
                  continue;
                }
                const auto index = static_cast<std::uint32_t>((row * found->width) + column);
                const std::uint16_t read = call.core.mem_r16(facts.checkPixels + (index * 2u));
                ++checked;
                if (read != *expected) {
                  first = wrong == 0 ? lucent::format(" first at {},{}: read 0x{:04X} drawn 0x{:04X}",
                                                      found->x + column,
                                                      found->y + row,
                                                      read,
                                                      *expected)
                                     : first;
                  ++wrong;
                }
              }
            }
            call.reply =
                lucent::format("{} (frame {}): {} of {} pixels differ{}", found->scene, frame, wrong, checked, first);
          },
  });
  section("CPU");
  verb({
      .name = "divides",
      .summary = "LO and HI of the guest's divide cases against the R3000A's",
      .run =
          [](const DebugCall &call) {
            std::uint32_t at = session(call.core).facts.divideResults;
            std::size_t wrong = 0;
            std::string lines;
            for (const DivideCase &expected : kDivideCases) {
              const std::uint32_t lo = call.core.mem_r32(at);
              const std::uint32_t hi = call.core.mem_r32(at + 4u);
              at += 8u;
              const bool right = lo == expected.lo && hi == expected.hi;
              wrong += right ? 0u : 1u;
              lines +=
                  lucent::format("\n{}: lo=0x{:08X} hi=0x{:08X} {}", expected.name, lo, hi, right ? "ok" : "WRONG");
            }
            call.reply = lucent::format("{} of {} divides wrong{}", wrong, kDivideCases.size(), lines);
          },
  });
}

} // namespace psx::testprog
