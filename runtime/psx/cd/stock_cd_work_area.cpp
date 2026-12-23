#include "stock_cd_work_area.h"

#include "core.h"
#include "r3000_decode.h"

#include <algorithm>
#include <array>
#include <vector>

namespace psx::cd {
namespace {

// Longer than any libcd command routine (CD_cw is 0x2A0 bytes); a walk ends at the routine's `jr ra`.
constexpr uint32_t kRoutineWords = 0x200;
constexpr uint32_t kModeOffset = 4;
constexpr uint32_t kCommandOffset = 5;
constexpr uint32_t kStatusBeforePosition = 12;

// What one linear pass over a routine sees: the constant addresses it stores register bytes to and
// the routines it calls.
struct RoutineScan {
  std::vector<uint32_t> byteStores;
  std::vector<uint32_t> calls;
};

RoutineScan scanRoutine(Core &core, uint32_t entry) {
  RoutineScan scan;
  std::array<std::optional<uint32_t>, 32> constants{};
  bool returned = false;
  for (uint32_t index = 0; index < kRoutineWords; ++index) {
    const uint32_t address = entry + index * 4u;
    const uint32_t instruction = core.mem_r32(address);
    const uint32_t op = cpu::primaryOpcode(instruction);
    const uint32_t rs = cpu::rsField(instruction);
    const uint32_t rt = cpu::rtField(instruction);
    if (op == cpu::kLui) {
      constants[rt] = cpu::immediate(instruction) << 16u;
    } else if (op == cpu::kAddiu && constants[rs]) {
      constants[rt] = *constants[rs] + cpu::signedImmediate(instruction);
    } else if (op == cpu::kSb && constants[rs]) {
      if (rt != 0) { // cleared flags sit in adjacent bytes too
        scan.byteStores.push_back(*constants[rs] + cpu::signedImmediate(instruction));
      }
    } else {
      if (op == cpu::kJal) {
        scan.calls.push_back((address & 0xF0000000u) | ((instruction & 0x03FFFFFFu) << 2u));
      }
      constants[cpu::immediateGprWrite(instruction)].reset();
      constants[cpu::delayedLoadTarget(instruction)].reset();
    }
    if (returned) {
      break; // the delay slot of `jr ra`
    }
    returned = op == cpu::kSpecial && cpu::functField(instruction) == cpu::kJr && rs == cpu::kRa;
  }
  return scan;
}

// CD_cw is the routine that stores a word's bytes 0 and 1: the mode and the command.
std::optional<uint32_t> storedPosition(const RoutineScan &scan) {
  for (const uint32_t store : scan.byteStores) {
    if (store % 4u == kCommandOffset % 4u && std::ranges::find(scan.byteStores, store - 1u) != scan.byteStores.end()) {
      return store - kCommandOffset;
    }
  }
  return std::nullopt;
}

} // namespace

std::optional<StockCommandWorkArea> findStockCommandWorkArea(Core &core, std::span<const uint32_t> entries) {
  std::optional<uint32_t> position;
  const auto agrees = [&position](std::optional<uint32_t> found) {
    if (found && position && *position != *found) {
      return false;
    }
    position = found ? found : position;
    return true;
  };
  for (const uint32_t entry : entries) {
    if (entry == 0) {
      continue;
    }
    const RoutineScan scan = scanRoutine(core, entry);
    const std::optional<uint32_t> own = storedPosition(scan);
    if (!agrees(own)) {
      return std::nullopt;
    }
    if (own) {
      continue; // CD_cw itself: its callees store the interrupt flags, which can pass for the two bytes
    }
    for (const uint32_t callee : scan.calls) {
      if (!agrees(storedPosition(scanRoutine(core, callee)))) {
        return std::nullopt;
      }
    }
  }
  if (!position) {
    return std::nullopt;
  }
  return StockCommandWorkArea{.lastPositionAddress = *position,
                              .lastModeAddress = *position + kModeOffset,
                              .lastCommandAddress = *position + kCommandOffset,
                              .statusAddress = *position - kStatusBeforePosition};
}

void publishStockCommandWorkArea(Core &core, const StockCommandWorkArea &workArea, StockCdCommand sent) {
  const uint8_t command = sent.command;
  const uint32_t parameter = sent.parameter;
  if (workArea.lastCommandAddress) {
    core.mem_w8(workArea.lastCommandAddress, command);
  }
  if (!parameter) {
    return;
  }
  if (command == 0x02u && workArea.lastPositionAddress) {
    for (uint32_t index = 0; index < 4u; ++index) {
      core.mem_w8(workArea.lastPositionAddress + index, core.mem_r8(parameter + index));
    }
  } else if (command == 0x0Eu && workArea.lastModeAddress) {
    core.mem_w8(workArea.lastModeAddress, core.mem_r8(parameter));
  }
}

void publishStockStatus(Core &core,
                        const StockCommandWorkArea &workArea,
                        uint8_t command,
                        std::span<const uint8_t> response) {
  // GetlocL and GetlocP answer with a position and no status.
  if (workArea.statusAddress == 0 || command == 0x10u || command == 0x11u) {
    return;
  }
  core.mem_w32(workArea.statusAddress, response[0]);
  core.mem_w32(workArea.statusAddress + 4u, response[1]);
}

} // namespace psx::cd
