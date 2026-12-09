#pragma once

#include "execution_exit.h"
#include "function_reach.h"
#include "guest_address_range.h"
#include "guest_memory_map.h"
#include "invalidation.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>

class Core;

namespace psx::cpu {

inline constexpr std::size_t kMaxObservedStoreTargets = 8;

enum class StoreObservationPhase : std::uint8_t {
  Before,
  After,
};

// The destination of a load/store: gpr[rs] + sign_extend16(word); an unsigned displacement lands 0x10000 high.
struct ResolvedStoreTarget {
  std::uint32_t address = 0;
  std::uint32_t value = 0;
  std::uint32_t baseRegister = 0;
  std::uint32_t sourceRegister = 0;
  std::int32_t displacement = 0;
  bool valid = false;
};

// Views are valid only during the read-only callback: gpr is r0..r31 then LO and HI.
struct StoreObservation {
  std::uint32_t guestPc = 0;
  StoreObservationPhase phase = StoreObservationPhase::Before;
  std::uint32_t guestCycle = 0; // Relative to the current execution segment.
  std::uint32_t instruction = 0;
  ResolvedStoreTarget target{};
  std::span<const std::uint32_t, 34> gpr;
  std::span<const std::uint32_t, 32> cp0;
  std::span<const std::uint32_t, 32> cp2Data;
  std::span<const std::uint32_t, 32> cp2Control;
};

using StoreObserverCallback = void (*)(const StoreObservation &, void *) noexcept;

enum class StoreObserverStatus : std::uint8_t {
  Configured,
  InvalidConfiguration,
};

struct StoreObserverTargetCounts {
  std::uint32_t guestPc = 0;
  std::uint64_t before = 0;
  std::uint64_t after = 0;
  // First and last destinations: a store that always lands on one address differs from one that moves.
  ResolvedStoreTarget lastTarget{};
  ResolvedStoreTarget firstTarget{};
  std::uint64_t distinctTargets = 0;
  ResolvedStoreTarget previousTarget{};
};

struct StoreObserverReport {
  // Counts start at the last successful arm and remain readable after disarm.
  std::array<StoreObserverTargetCounts, kMaxObservedStoreTargets> targets{};
  std::size_t targetCount = 0;
  bool armed = false;
  std::uint64_t executedInstructions = 0;
  std::uint64_t observations = 0;
};

struct ExecutorCounters {
  std::uint64_t calls = 0;
  // Block entries: the points where host dispatch, guest return and pending work are checked.
  std::uint64_t executedBlocks = 0;
  std::uint64_t executedInstructions = 0;
  std::uint64_t hostDispatches = 0;
  std::uint64_t invalidations = 0;
  // `invalidations` split by who asked, indexed by ExecutableWriteSource.
  std::array<std::uint64_t, kExecutableWriteSourceCount> invalidationsBySource{};
  std::uint64_t faults = 0;
  // Guest loads and stores, device addresses and not.
  std::uint64_t memoryAccesses = 0;
  // Device accesses that committed guest time mid-segment; a commit of 0 instructions is not counted.
  std::uint64_t deviceClockCommits = 0;
  std::uint64_t deviceClockCommitInstructions = 0;
  // Budget exits by whether the resume pc they hand back lies in a loaded code image.
  std::uint64_t budgetExits = 0;
  std::uint64_t budgetExitPcInCodeImage = 0;
  std::uint64_t budgetExitPcOutsideCodeImage = 0;
};

// Runs guest code over Core's registers and memory, each block on the run-time recompiler where the host has a
// backend and on the reference interpreter otherwise. A block ends after an unconditional jump's delay slot, at a
// syscall or a Status/Cause write, or at a taken branch that leaves it, and each block entry is where host
// dispatch, the requested guest return and pending work are checked.
class ExecutorTrace;

class GuestExecutor {
public:
  explicit GuestExecutor(Core &core);
  ~GuestExecutor();
  GuestExecutor(const GuestExecutor &) = delete;
  GuestExecutor &operator=(const GuestExecutor &) = delete;

  // Service native/HLE boundaries until a requested typed exit, fault, or finite budget exhaustion.
  ExecutionResult executeUntilExit(std::uint32_t guestAddress, ExecutionBudget budget);
  ExecutionResult executeFunction(std::uint32_t guestAddress, std::uint32_t returnAddress, ExecutionBudget budget);
  // Ends the running segment at its next block entry; safe from another thread.
  void requestStop();
  // Whether guest blocks run as translated host code, so a write to guest bytes can stale any.
  [[nodiscard]] bool translates() const {
    return codeWords_ != nullptr;
  }
  // Whether a store of `bytes` at `address`, a word or a burst inside main RAM, reaches a word some translated block
  // was read from. Every other store skips the invalidation owner, so it costs a masked test per 64 words.
  [[nodiscard]] bool storeReachesCode(std::uint32_t address, std::uint32_t bytes) const {
    const std::optional<std::uint32_t> offset = mainRamOffset(address);
    if (codeWords_ == nullptr || !offset || bytes == 0) {
      return false;
    }
    const std::uint32_t first = *offset >> 2;
    const std::uint32_t last = std::min(*offset + bytes - 1u, kMainRamBytes - 1u) >> 2;
    const std::uint64_t from = ~std::uint64_t{0} << (first & 63u);
    const std::uint64_t to = ~std::uint64_t{0} >> (63u - (last & 63u));
    std::uint32_t group = first >> 6;
    if (group == last >> 6) {
      return (codeWords_[group] & from & to) != 0;
    }
    if ((codeWords_[group] & from) != 0) {
      return true;
    }
    while (++group < last >> 6) {
      if (codeWords_[group] != 0) {
        return true;
      }
    }
    return (codeWords_[group] & to) != 0;
  }
  // Guest bytes changed: every translated block read from them is dropped, and the write is counted.
  void invalidate(GuestAddressRange range, ExecutableWriteSource source = ExecutableWriteSource::Native);
  void invalidateAll(ExecutableWriteSource source = ExecutableWriteSource::Native);
  // Diagnostic only. Empty targets plus null callback/context disarm. The callback must not mutate
  // guest state, re-enter the executor, or retain snapshot views beyond the call. Context must
  // outlive the armed period; disarm before destroying it.
  StoreObserverStatus
  configureStoreObserver(std::span<const std::uint32_t> targets, StoreObserverCallback callback, void *context);
  StoreObserverReport storeObserverReport() const;
  // Record every guest pc passing a block entry into `reach` (runtime/cpu/function_reach.h).
  void attachFunctionReach(std::unique_ptr<FunctionReach> reach);
  const ExecutorCounters &counters() const;
  // Diagnostic only, before the first guest instruction: run every block on the interpreter (the reference side of
  // the recompiler differential), and record block entries to `trace` (runtime/cpu/executor_trace.h).
  void interpretOnly();
  void noLinking(); // translated blocks never jump to each other directly (PSXPORT_EXEC_NOLINK)
  void attachTrace(std::unique_ptr<ExecutorTrace> trace);

private:
  ExecutionResult executeWithBoundary(std::uint32_t guestAddress,
                                      std::optional<std::uint32_t> returnAddress,
                                      bool dispatchHostServices,
                                      ExecutionBudget budget);
  struct Impl;
  std::unique_ptr<Impl> impl_;
  const std::uint64_t *codeWords_ = nullptr; // the recompiler's code-word bitmap; null while interpreting
};

} // namespace psx::cpu
