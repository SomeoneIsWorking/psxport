#include "recompiler.h"

#include "arm64_translator.h"
#include "core.h"
#include "cpu_divide.h"
#include "executor_state.h"
#include "guest_memory_map.h"
#include "r3000_decode.h"
#include "x86_64_translator.h"

#include <lucent/log.h>

#include <string>

namespace psx::cpu::recompiler {
namespace {

// Translated code for one executor; when full, every block is dropped and translation starts over.
constexpr std::size_t kCodeMemoryBytes = std::size_t{32} << 20;
// Blocks longer than this run on the interpreter.
constexpr std::size_t kMaxBlockInstructions = 1024;

Recompiler &owner(JitContext *context) {
  return *static_cast<Recompiler *>(context->owner);
}

// The backends: AArch64 and x86-64 (PSXPORT_JIT_CALL).
#if defined(__aarch64__)
#define PSXPORT_RECOMPILER_BACKEND 1
LinkedCode translateHost(const ScannedBlock &block, CodeMemory &memory) {
  return translateArm64(block, memory);
}
void patchLinkHost(CodeMemory &memory, void *site, const void *linkedEntry) {
  patchLinkArm64(memory, site, linkedEntry);
}
void unpatchLinkHost(CodeMemory &memory, void *site) {
  unpatchLinkArm64(memory, site);
}
#elif defined(__x86_64__)
#define PSXPORT_RECOMPILER_BACKEND 1
LinkedCode translateHost(const ScannedBlock &block, CodeMemory &memory) {
  return translateX86_64(block, memory);
}
void patchLinkHost(CodeMemory &memory, void *site, const void *linkedEntry) {
  patchLinkX86_64(memory, site, linkedEntry);
}
void unpatchLinkHost(CodeMemory &memory, void *site) {
  unpatchLinkX86_64(memory, site);
}
#else
// No backend: create() refuses, so nothing is ever translated.
LinkedCode translateHost(const ScannedBlock &, CodeMemory &) {
  return {};
}
#endif

} // namespace

std::unique_ptr<Recompiler> Recompiler::create(ExecutorState &state) {
#if defined(PSXPORT_RECOMPILER_BACKEND)
  std::unique_ptr<CodeMemory> memory = CodeMemory::create(kCodeMemoryBytes);
  if (memory == nullptr) {
    lucent::warn("recompiler",
                 "the host refused {} MiB of executable memory; guest code is interpreted",
                 kCodeMemoryBytes >> 20);
    return nullptr;
  }
  return std::unique_ptr<Recompiler>(new Recompiler(state, std::move(memory)));
#else
  (void)state;
  return nullptr;
#endif
}

Recompiler::Recompiler(ExecutorState &state, std::unique_ptr<CodeMemory> memory)
    : state_(state), memory_(std::move(memory)) {
  Core &core = state.core;
  context_.gpr = core.r;
  context_.ram = core.ram;
  context_.cop0 = core.cop0;
  context_.executed = &state.executed;
  context_.memoryAccesses = &state.counters.memoryAccesses;
  context_.stop = reinterpret_cast<const std::uint8_t *>(&state.stopRequested);
  context_.scratch = core.scratch;
  const VertexPlaces::LoadGate gate = core.vertexPlaces.loadGate();
  context_.tracking = gate.tracking;
  context_.carriedMask = gate.carriedMask;
  context_.faceLoadMask = gate.faceLoadMask;
  context_.placedWords = gate.placedWords;
  context_.owner = this;
  context_.helpers[kHelperLoad] = reinterpret_cast<void *>(&helperLoad);
  context_.helpers[kHelperLoadUnaligned] = reinterpret_cast<void *>(&helperLoadUnaligned);
  context_.helpers[kHelperStore] = reinterpret_cast<void *>(&helperStore);
  context_.helpers[kHelperLwc2] = reinterpret_cast<void *>(&helperLwc2);
  context_.helpers[kHelperGteCommand] = reinterpret_cast<void *>(&helperGteCommand);
  context_.helpers[kHelperMfc2] = reinterpret_cast<void *>(&helperMfc2);
  context_.helpers[kHelperCfc2] = reinterpret_cast<void *>(&helperCfc2);
  context_.helpers[kHelperMtc2] = reinterpret_cast<void *>(&helperMtc2);
  context_.helpers[kHelperCtc2] = reinterpret_cast<void *>(&helperCtc2);
  context_.helpers[kHelperMtc0] = reinterpret_cast<void *>(&helperMtc0);
  context_.helpers[kHelperRfe] = reinterpret_cast<void *>(&helperRfe);
  context_.helpers[kHelperDiv] = reinterpret_cast<void *>(&helperDiv);
  context_.helpers[kHelperDivu] = reinterpret_cast<void *>(&helperDivu);
  context_.helpers[kHelperEnterLinked] = reinterpret_cast<void *>(&helperEnterLinked);
  context_.checkInterrupt = reinterpret_cast<const std::uint8_t *>(&state.checkInterrupt);
  cache_.onDrop(&unlinkIncoming, this);
}

Recompiler::~Recompiler() {
  logReport();
}

BlockOutcome Recompiler::interpret(std::uint32_t pc, SegmentLimits limits, Refusal reason) {
  ++counters_.interpreted[static_cast<std::size_t>(reason)];
  return interpretBlock(state_, pc, pc, limits);
}

CompiledBlock *Recompiler::compile(std::uint32_t pc) {
  const ScannedBlock scanned = scanBlock(state_, pc, kMaxBlockInstructions);
  CompiledBlock block;
  block.pc = pc;
  block.refusal = scanned.refusal;
  if (scanned.refusal == Refusal::NotMainRam) {
    return nullptr;
  }
  block.ramBegin = scanned.ramBegin;
  block.ramEnd = scanned.ramBegin + static_cast<std::uint32_t>(scanned.code.size() * 4u);
  if (block.ramEnd > kMainRamBytes) {
    block.ramEnd = kMainRamBytes;
  }
  if (scanned.refusal == Refusal::None) {
    block.entryConflicts = loadDelayConflicts(scanned.code.front().word);
    LinkedCode translated = translateHost(scanned, *memory_);
    if (translated.code == nullptr) {
      if (running_ != nullptr) {
        block.refusal = Refusal::CodeMemoryBusy;
        return nullptr;
      }
      cache_.clear();
      memory_->reset();
      linkFrom_ = nullptr;
      ++counters_.flushes;
      translated = translateHost(scanned, *memory_);
      if (translated.code == nullptr) {
        block.refusal = Refusal::TooLong;
      }
    }
    block.code = translated.code;
    block.linkedEntry = translated.linkedEntry;
    block.sites.reserve(translated.sites.size());
    for (const LinkSite &site : translated.sites) {
      block.sites.push_back({site, nullptr});
    }
    if (block.code != nullptr) {
      ++counters_.translated;
      counters_.translatedInstructions += scanned.code.size();
      const std::size_t before = memory_->used();
      (void)before;
    }
  }
  return cache_.insert(block);
}

BlockOutcome Recompiler::runBlock(std::uint32_t pc, SegmentLimits limits) {
  if (state_.storeReport.armed) {
    return interpret(pc, limits, Refusal::StoreObserverArmed);
  }
  CompiledBlock *block = cache_.find(pc);
  if (block == nullptr) {
    block = compile(pc);
    if (block == nullptr) {
      return interpret(
          pc, limits, physical(pc) < kRamMirrorSpan && (pc & 3u) == 0 ? Refusal::CodeMemoryBusy : Refusal::NotMainRam);
    }
  }
  if (block->code == nullptr) {
    return interpret(pc, limits, block->refusal);
  }
  if (linkFrom_ != nullptr) {
    link(*block);
  }
  DelayedLoad &pending = state_.pending;
  if (pending.reg != 0) {
    if ((block->entryConflicts & (1u << pending.reg)) != 0) {
      return interpret(pc, limits, Refusal::PendingLoadAtEntry);
    }
    state_.core.r[pending.reg] = pending.value;
    pending.reg = 0;
  }
  context_.segmentEnd = limits.start + limits.budget;
  context_.selfModified = 0;
  context_.pendingReg = 0;
  context_.linkSite = 0;
  context_.entered = 0;
  segmentStart_ = limits.start;
  running_ = block;
  ++counters_.translatedRuns;
  const auto exit = static_cast<JitExit>(block->code(&context_));
  // A linked chain ends in whichever block it reached.
  CompiledBlock *const last = const_cast<CompiledBlock *>(running_);
  running_ = nullptr;
  if (linking_ && context_.linkSite != 0 && last->valid) {
    linkFrom_ = last;
    linkSite_ = context_.linkSite - 1u;
  }
  if (context_.pendingReg != 0) {
    pending = {context_.pendingReg, context_.pendingValue};
  }
  const std::uint32_t exitPc = context_.exitPc;
  switch (exit) {
  case JitExit::Entry:
    return {BlockEnd::Entry, exitPc, exitPc + 4u, nullptr, context_.entered != 0};
  case JitExit::Syscall:
    return {BlockEnd::Syscall, exitPc, exitPc + 4u, nullptr};
  case JitExit::Break:
    return {BlockEnd::Break, exitPc, exitPc + 4u, nullptr};
  case JitExit::Fault: {
    ++state_.counters.faults;
    std::uint32_t word = 0;
    state_.fetch(exitPc, word);
    const char *fault = unknownInstructionFault(word);
    return {BlockEnd::Fault, exitPc, exitPc + 4u, fault != nullptr ? fault : "unknown instruction"};
  }
  case JitExit::Resume:
    ++counters_.resumes;
    return interpretBlock(state_, exitPc, last->pc, limits);
  }
  return {BlockEnd::Fault, exitPc, exitPc + 4u, "translated block returned an unknown exit"};
}

// The site the previous block left through, patched to `target` when it is what that site reaches.
void Recompiler::link(CompiledBlock &target) {
  CompiledBlock &from = *linkFrom_;
  linkFrom_ = nullptr;
  if (!from.valid || !target.valid || target.linkedEntry == nullptr || linkSite_ >= from.sites.size()) {
    return;
  }
  OutgoingLink &site = from.sites[linkSite_];
  if (site.site.targetPc != target.pc || site.linkedTo != nullptr) {
    return;
  }
#if defined(PSXPORT_RECOMPILER_BACKEND)
  patchLinkHost(*memory_, site.site.site, target.linkedEntry);
#endif
  site.linkedTo = &target;
  target.incoming.emplace_back(&from, linkSite_);
  ++counters_.linksPatched;
}

// A dropped block's incoming sites go back to their unlinked exits; its own links are forgotten with it.
void Recompiler::unlinkIncoming(void *self, CompiledBlock &block) {
  auto &recompiler = *static_cast<Recompiler *>(self);
  for (const auto &[from, index] : block.incoming) {
    OutgoingLink &site = from->sites[index];
    if (site.linkedTo == &block) {
#if defined(PSXPORT_RECOMPILER_BACKEND)
      unpatchLinkHost(*recompiler.memory_, site.site.site);
#endif
      site.linkedTo = nullptr;
    }
  }
  block.incoming.clear();
  if (recompiler.linkFrom_ == &block) {
    recompiler.linkFrom_ = nullptr;
  }
}

// A linked exit reached `pc`'s block: the executor's block entry runs as the dispatcher would run it.
std::uint32_t PSXPORT_JIT_CALL Recompiler::helperEnterLinked(JitContext *context, std::uint32_t pc) {
  auto &self = *static_cast<Recompiler *>(context->owner);
  CompiledBlock *const target = self.cache_.find(pc);
  if (self.enterBlock_ == nullptr || self.state_.storeReport.armed || target == nullptr || target->code == nullptr) {
    return 2;
  }
  if (self.enterBlock_(self.enterContext_, pc, &target->verdict)) {
    return 1;
  }
  self.running_ = target;
  ++self.counters_.translatedRuns;
  ++self.counters_.linkedEntries;
  return 0;
}

void Recompiler::invalidate(GuestAddressRange range) {
  const std::uint32_t begin = range.begin;
  const std::uint32_t end = range.end < kRamMirrorSpan ? range.end : kRamMirrorSpan;
  if (begin >= end) {
    return;
  }
  if (end - begin >= kMainRamBytes) {
    invalidateAll();
    return;
  }
  const std::uint32_t first = begin & (kMainRamBytes - 1u);
  const std::uint32_t last = first + (end - begin);
  bool dropped = false;
  if (last <= kMainRamBytes) {
    dropped = cache_.invalidateRam(first, last);
  } else {
    dropped = cache_.invalidateRam(first, kMainRamBytes);
    dropped = cache_.invalidateRam(0, last - kMainRamBytes) || dropped;
  }
  if (dropped) {
    ++counters_.dropped;
  }
}

void Recompiler::invalidateAll() {
  if (cache_.liveBlocks() != 0) {
    ++counters_.dropped;
  }
  cache_.invalidateRam(0, kMainRamBytes);
}

void Recompiler::logReport() const {
  std::string refused;
  std::uint64_t interpreted = 0;
  for (std::size_t reason = 1; reason < counters_.interpreted.size(); ++reason) {
    interpreted += counters_.interpreted[reason];
    if (counters_.interpreted[reason] != 0) {
      refused += lucent::format(" {}={}", refusalName(static_cast<Refusal>(reason)), counters_.interpreted[reason]);
    }
  }
  if (counters_.translatedRuns == 0 && interpreted == 0) {
    return; // dropped before any block ran (PSXPORT_EXEC_INTERPRET)
  }
  lucent::info("recompiler",
               "translated={} blocks ({} guest instructions, {} KiB of host code in use) translated_runs={} "
               "linked_entries={} links_patched={} interpreted_runs={} resumes={} invalidations_that_dropped={} "
               "flushes={}; interpreted by reason:{}",
               counters_.translated,
               counters_.translatedInstructions,
               memory_->used() >> 10,
               counters_.translatedRuns,
               counters_.linkedEntries,
               counters_.linksPatched,
               interpreted,
               counters_.resumes,
               counters_.dropped,
               counters_.flushes,
               refused.empty() ? " none" : refused);
}

// ---- Helpers ---------------------------------------------------------------------------------

std::uint32_t PSXPORT_JIT_CALL Recompiler::helperLoad(JitContext *context,
                                                      std::uint32_t instruction,
                                                      std::uint32_t address) {
  return owner(context).state_.loadValue(instruction, address);
}

std::uint32_t PSXPORT_JIT_CALL Recompiler::helperLoadUnaligned(JitContext *context,
                                                               std::uint32_t instruction,
                                                               std::uint32_t address,
                                                               std::uint32_t base) {
  return owner(context).state_.loadUnaligned(instruction, address, base);
}

std::uint32_t PSXPORT_JIT_CALL Recompiler::helperStore(JitContext *context,
                                                       std::uint32_t instruction,
                                                       std::uint32_t pc,
                                                       std::uint32_t address) {
  Recompiler &self = owner(context);
  ExecutorState &state = self.state_;
  state.storeInstruction(instruction, pc, address, static_cast<std::uint32_t>(state.executed - self.segmentStart_));
  if (self.running_ != nullptr && !self.running_->valid) {
    context->selfModified = 1;
    return 1;
  }
  return 0;
}

void PSXPORT_JIT_CALL Recompiler::helperLwc2(JitContext *context, std::uint32_t instruction, std::uint32_t address) {
  owner(context).state_.loadToGte(instruction, address);
}

void PSXPORT_JIT_CALL Recompiler::helperGteCommand(JitContext *context, std::uint32_t instruction) {
  owner(context).state_.core.gte().execute(instruction);
}

std::uint32_t PSXPORT_JIT_CALL Recompiler::helperMfc2(JitContext *context, std::uint32_t instruction) {
  ExecutorState &state = owner(context).state_;
  const std::uint32_t value = state.readGteData(rdField(instruction));
  state.cop2Transfer(instruction, value);
  return value;
}

std::uint32_t PSXPORT_JIT_CALL Recompiler::helperCfc2(JitContext *context, std::uint32_t instruction) {
  ExecutorState &state = owner(context).state_;
  const std::uint32_t value = state.core.gte().readControl(rdField(instruction));
  state.cop2Transfer(instruction, value);
  return value;
}

void PSXPORT_JIT_CALL Recompiler::helperMtc2(JitContext *context, std::uint32_t instruction, std::uint32_t value) {
  owner(context).state_.moveToGte(instruction, value);
}

void PSXPORT_JIT_CALL Recompiler::helperCtc2(JitContext *context, std::uint32_t instruction, std::uint32_t value) {
  ExecutorState &state = owner(context).state_;
  state.core.gte().writeControl(rdField(instruction), value);
  state.cop2Transfer(instruction, value);
}

void PSXPORT_JIT_CALL Recompiler::helperMtc0(JitContext *context, std::uint32_t reg, std::uint32_t value) {
  owner(context).state_.writeCop0(reg, value);
}

void PSXPORT_JIT_CALL Recompiler::helperRfe(JitContext *context) {
  owner(context).state_.returnFromException();
}

void PSXPORT_JIT_CALL Recompiler::helperDiv(JitContext *context, std::uint32_t numerator, std::uint32_t denominator) {
  Core &core = owner(context).state_.core;
  const Division operands{numerator, denominator};
  core.lo = quotient(operands);
  core.hi = remainder(operands);
}

void PSXPORT_JIT_CALL Recompiler::helperDivu(JitContext *context, std::uint32_t numerator, std::uint32_t denominator) {
  Core &core = owner(context).state_.core;
  core.lo = denominator == 0 ? 0xFFFFFFFFu : numerator / denominator;
  core.hi = denominator == 0 ? numerator : numerator % denominator;
}

} // namespace psx::cpu::recompiler
