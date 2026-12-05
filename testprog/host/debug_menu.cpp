#include "debug_menu.h"

#include "core.h"
#include "gpu_device.h"
#include "runtime.h"

#include <algorithm>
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
      .summary = "The checked scene's VRAM as readers see it against gpu.c's",
      .run =
          [](const DebugCall &call) {
            const std::uint32_t scene = call.core.mem_r32(session(call.core).facts.scene);
            const auto found = std::ranges::find_if(kCheckRects, [&](const CheckRect &rect) {
              return scene < kSceneNames.size() && rect.scene == kSceneNames[scene];
            });
            if (found == kCheckRects.end()) {
              call.reply = "error: the scene shown is not a checked scene";
              return;
            }
            const psx::gpu::VramRect rect{found->x, found->y, found->width, found->height};
            const std::span<const std::uint16_t> ours = call.core.gpuDevice().vram().settled(rect);
            const std::span<const std::uint16_t> device = call.core.gpuDevice().drawnVram().settled(rect);
            int wrong = 0;
            std::string first;
            for (int y = rect.y; y < rect.y + rect.height; ++y) {
              for (int x = rect.x; x < rect.x + rect.width; ++x) {
                const std::size_t at = (static_cast<std::size_t>(y) * psx::gpu::kVramWidth) + x;
                if (ours[at] != device[at]) {
                  first = wrong == 0
                              ? lucent::format(" first at {},{}: 0x{:04X} gpu.c 0x{:04X}", x, y, ours[at], device[at])
                              : first;
                  ++wrong;
                }
              }
            }
            call.reply =
                lucent::format("{}: {} of {} pixels differ{}", found->scene, wrong, rect.width * rect.height, first);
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
