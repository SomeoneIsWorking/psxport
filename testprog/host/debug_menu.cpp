#include "debug_menu.h"

#include "checked_scenes.h"
#include "core.h"
#include "gpu_device.h"
#include "runtime.h"

#include <lucent/log.h>

namespace psx::testprog {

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
            const std::string_view name = scene < kSceneNames.size() ? kSceneNames[scene] : std::string_view();
            if (!isCheckedScene(name)) {
              call.reply = "error: the scene shown is not a checked scene";
              return;
            }
            const CheckedFrame at{.frame = call.core.mem_r32(facts.checkFrame),
                                  .sceneStart = call.core.mem_r32(facts.sceneStart)};
            const auto rectWord = [&](std::uint32_t i) {
              return static_cast<int>(call.core.mem_r32(facts.checkRect + (i * 4u)));
            };
            const int x = rectWord(0);
            const int y = rectWord(1);
            const int width = rectWord(2);
            const int height = rectWord(3);
            const psx::gpu::DeviceVram vram = call.core.gpuDevice().vram();
            int wrong = 0;
            int checked = 0;
            std::string first;
            for (int row = 0; row < height; ++row) {
              for (int column = 0; column < width; ++column) {
                const std::optional<std::uint16_t> expected = expectedPixel(name, at, {column, row}, vram);
                if (!expected) {
                  continue;
                }
                const auto index = static_cast<std::uint32_t>((row * width) + column);
                const std::uint16_t read = call.core.mem_r16(facts.checkPixels + (index * 2u));
                ++checked;
                if (read != *expected) {
                  first =
                      wrong == 0
                          ? lucent::format(
                                " first at {},{}: read 0x{:04X} drawn 0x{:04X}", x + column, y + row, read, *expected)
                          : first;
                  ++wrong;
                }
              }
            }
            call.reply =
                lucent::format("{} (frame {}): {} of {} pixels differ{}", name, at.frame, wrong, checked, first);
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
