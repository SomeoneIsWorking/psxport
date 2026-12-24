// recompiler.h — psxport's run-time recompiler: guest blocks translated to host code as they are first entered,
// run in place of the interpreter, and dropped when their bytes change.
#pragma once

#include "block_cache.h"
#include "block_scan.h"
#include "code_memory.h"
#include "guest_address_range.h"
#include "guest_interpreter.h"
#include "jit_context.h"

#include <array>
#include <cstdint>
#include <memory>

namespace psx::cpu::recompiler {

struct RecompilerCounters {
  std::uint64_t translated = 0;
  std::uint64_t translatedInstructions = 0;
  std::uint64_t translatedBytes = 0;
  std::uint64_t translatedRuns = 0;
  // Block runs the interpreter took instead, by reason.
  std::array<std::uint64_t, static_cast<std::size_t>(Refusal::Count)> interpreted{};
  std::uint64_t resumes = 0;
  std::uint64_t flushes = 0;
  std::uint64_t dropped = 0;
  // Block linking: sites patched, and block entries made through a link (each one a kHelperEnterLinked call).
  std::uint64_t linksPatched = 0;
  std::uint64_t linkedEntries = 0;
};

// One executor's recompiler. It translates from guest memory at run time, never saves a translation, and keeps the
// executor contract: a translated block runs on Core's registers, sends every store and every non-RAM load through
// the same ExecutorState paths as the interpreter, keeps branch and load delay slots, and returns at the block end
// the interpreter would reach, so block entries (native dispatch, guest return, pending work) are unchanged.
class Recompiler {
public:
  // Null on a host with no backend or no executable memory: the executor interprets there.
  static std::unique_ptr<Recompiler> create(ExecutorState &state);
  ~Recompiler();
  Recompiler(const Recompiler &) = delete;
  Recompiler &operator=(const Recompiler &) = delete;

  // Runs the block entered at `pc` to its end, translated when it can be, on the interpreter otherwise.
  BlockOutcome runBlock(std::uint32_t pc, SegmentLimits limits);
  // A physical guest range whose bytes changed (runtime/cpu/invalidation.cpp): every block read from it is dropped.
  void invalidate(GuestAddressRange physicalRange);
  void invalidateAll();
  // Diagnostic: leave every link site unlinked (PSXPORT_EXEC_NOLINK), the recompiler before block linking.
  void disableLinking() {
    linking_ = false;
  }
  // The executor's block entry, which a linked entry runs: true when the entry stops the segment at a boundary.
  void setBlockEntry(bool (*enter)(void *, std::uint32_t, RememberedVerdict *), void *context) {
    enterBlock_ = enter;
    enterContext_ = context;
  }

  [[nodiscard]] const RecompilerCounters &counters() const {
    return counters_;
  }
  [[nodiscard]] const std::uint64_t *codeWords() const {
    return cache_.codeWords();
  }
  void logReport() const;

private:
  Recompiler(ExecutorState &state, std::unique_ptr<CodeMemory> memory);
  CompiledBlock *compile(std::uint32_t pc);
  BlockOutcome interpret(std::uint32_t pc, SegmentLimits limits, Refusal reason);

  // Helpers called from translated code.
  static std::uint32_t PSXPORT_JIT_CALL helperLoad(JitContext *context,
                                                   std::uint32_t instruction,
                                                   std::uint32_t address);
  static std::uint32_t PSXPORT_JIT_CALL helperLoadUnaligned(JitContext *context,
                                                            std::uint32_t instruction,
                                                            std::uint32_t address,
                                                            std::uint32_t base);
  static std::uint32_t PSXPORT_JIT_CALL helperStore(JitContext *context,
                                                    std::uint32_t instruction,
                                                    std::uint32_t pc,
                                                    std::uint32_t address);
  static void PSXPORT_JIT_CALL helperLwc2(JitContext *context, std::uint32_t instruction, std::uint32_t address);
  static void PSXPORT_JIT_CALL helperGteCommand(JitContext *context, std::uint32_t instruction);
  static std::uint32_t PSXPORT_JIT_CALL helperMfc2(JitContext *context, std::uint32_t instruction);
  static std::uint32_t PSXPORT_JIT_CALL helperCfc2(JitContext *context, std::uint32_t instruction);
  static void PSXPORT_JIT_CALL helperMtc2(JitContext *context, std::uint32_t instruction, std::uint32_t value);
  static void PSXPORT_JIT_CALL helperCtc2(JitContext *context, std::uint32_t instruction, std::uint32_t value);
  static void PSXPORT_JIT_CALL helperMtc0(JitContext *context, std::uint32_t reg, std::uint32_t value);
  static void PSXPORT_JIT_CALL helperRfe(JitContext *context);
  static void PSXPORT_JIT_CALL helperDiv(JitContext *context, std::uint32_t numerator, std::uint32_t denominator);
  static void PSXPORT_JIT_CALL helperDivu(JitContext *context, std::uint32_t numerator, std::uint32_t denominator);
  static std::uint32_t PSXPORT_JIT_CALL helperEnterLinked(JitContext *context, std::uint32_t pc);
  static void unlinkIncoming(void *self, CompiledBlock &block);
  void link(CompiledBlock &target);

  ExecutorState &state_;
  std::unique_ptr<CodeMemory> memory_;
  BlockCache cache_;
  JitContext context_;
  RecompilerCounters counters_;
  // The translated block running now, whose own invalidation sends the rest of it to the interpreter.
  const CompiledBlock *running_ = nullptr;
  std::uint64_t segmentStart_ = 0;
  bool (*enterBlock_)(void *, std::uint32_t, RememberedVerdict *) = nullptr;
  void *enterContext_ = nullptr;
  // The site the last translated block left through, unlinked: patched to the next block when it is translated.
  CompiledBlock *linkFrom_ = nullptr;
  bool linking_ = true;
  std::uint32_t linkSite_ = 0;
};

} // namespace psx::cpu::recompiler
