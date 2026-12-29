#include "infinite_lives.h"

#include "core.h"
#include "enhancement_gate.h"

#include <algorithm>
#include <array>

namespace psx::game {
namespace {

psx::config::Var<long> cvInfiniteLives("PSXPORT_INFINITE_LIVES", 0, psx::config::kSaved);
const psx::config::Registration kRegistration{cvInfiniteLives};

constexpr std::array<const char *, 2> kOffOn{"Off", "On"};

} // namespace

bool infiniteLivesOn() {
  return psx::config::enh_int(cvInfiniteLives) != 0;
}

TitleIntSetting infiniteLivesSetting() {
  return {.id = "infinite_lives",
          .label = "Infinite lives",
          .unit = "",
          .var = &cvInfiniteLives,
          .range = {.min = 0, .max = 1, .step = 1},
          .labels = kOffOn,
          .preset = presetChosen(0)};
}

SpareLife::SpareLife(Core &core, LifeCount count) : core_(core), count_(count), on_(infiniteLivesOn()) {
  if (on_) {
    const std::int32_t lives = count_.byte ? static_cast<std::int8_t>(core_.mem_r8(count_.address))
                                           : static_cast<std::int32_t>(core_.mem_r32(count_.address));
    kept_ = std::max(lives, 0);
    write(kept_ + 1);
  }
}

SpareLife::~SpareLife() {
  if (on_) {
    write(kept_);
  }
}

void SpareLife::write(std::int32_t lives) {
  if (count_.byte) {
    core_.mem_w8(count_.address, static_cast<std::uint8_t>(lives));
  } else {
    core_.mem_w32(count_.address, static_cast<std::uint32_t>(lives));
  }
}

} // namespace psx::game
