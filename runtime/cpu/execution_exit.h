#pragma once

#include <cstdint>
#include <string>
#include <string_view>

class Core;

namespace psx::cpu {

enum class ExecutionExitReason : std::uint8_t {
  GuestReturn,
  BudgetExhausted,
  HostService,
  InterruptOrException,
  FrameBoundary,
  CooperativeYield,
  ProcessExit,
  ExceptionReturn, // the guest ended an interrupt through B0:0x17 ReturnFromException
  Fault,
};

struct ExecutionBudget {
  // Guest clock cycles, the unit of psx::frame::displayFieldCpuTicks.
  std::uint64_t cycles = 0;
  std::uint64_t maxHostDispatches = 0;

  static constexpr ExecutionBudget fromCycles(std::uint64_t value) {
    // Initialize separate finite allowances; callers may set maxHostDispatches independently.
    // Host transitions consume dispatch allowance, never fabricated guest cycles.
    return {value, value};
  }
  static ExecutionBudget currentTurn(const Core &core);
  // A frame driver's guest turn: the cycles left until the next field edge, so work the field already ran (a VBlank
  // handler, a CD callback) shortens it and the turn ends on the field grid.
  static ExecutionBudget untilFieldEdge(const Core &core);
};

struct ExecutionResult {
  ExecutionExitReason reason = ExecutionExitReason::Fault;
  std::uint32_t guestPc = 0;
  std::uint64_t cycles = 0;
  std::string detail{}; // why a non-return exit stopped; a guest return carries none

  constexpr bool returned() const {
    return reason == ExecutionExitReason::GuestReturn;
  }
};

const char *executionExitName(ExecutionExitReason reason);
bool requireGuestReturn(const ExecutionResult &result, std::string_view owner);

} // namespace psx::cpu
