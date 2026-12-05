// gte_op_log.h — the `gteops` channel: sampled GTE commands with the register file before and after, which
// tools/oracle/gte_compare replays through both GTEs.
#pragma once

#include "gte_state.h"

#include <lucent/log.h>

#include <cstdint>
#include <unordered_set>

namespace psx::cpu {

// One line per logged command:
//   gteop <instruction> <exactPlaces> <REG[64]> <FLAGS> <places[3] as 18 words> <REG[64]> <FLAGS> <places 18 words>
// every field 8 hex digits, the first file before the command and the second after it.
class GteOpLog {
public:
  // Each new instruction word is logged, and one command in every kSampleEvery after it.
  static constexpr std::uint64_t kSampleEvery = 997;
  static constexpr std::uint64_t kMaxLines = 40000;

  [[nodiscard]] bool enabled() const {
    return channel_.enabled();
  }
  void record(std::uint32_t instruction, const GteRegs &before, const GteRegs &after);

private:
  lucent::Channel channel_{"gteops"};
  std::unordered_set<std::uint32_t> seen_;
  std::uint64_t commands_ = 0;
  std::uint64_t lines_ = 0;
};

} // namespace psx::cpu
