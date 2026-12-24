#include "block_scan.h"

#include "executor_state.h"
#include "guest_memory_map.h"
#include "load_arrival.h"
#include "r3000_decode.h"

#include <algorithm>

namespace psx::cpu::recompiler {
namespace {

// The static target of a conditional branch at `pc`.
std::uint32_t branchTarget(std::uint32_t pc, std::uint32_t word) {
  return pc + 4u + (signedImmediate(word) << 2);
}

bool isConditionalBranch(std::uint32_t word) {
  const std::uint32_t op = primaryOpcode(word);
  return isBranchOrJump(word) && op != kSpecial && op != kJ && op != kJal;
}

// The interpreter's rule for a taken branch staying inside the block (guest_interpreter.cpp staysInBlock).
bool interpreterStays(const ExecutorState &state,
                      std::uint32_t blockStart,
                      std::uint32_t branchPc,
                      std::uint32_t target) {
  if (target < blockStart) {
    return false;
  }
  if (target <= branchPc + 4u) {
    return true;
  }
  for (std::uint32_t at = branchPc + 8u; at < target; at += 4u) {
    std::uint32_t word = 0;
    if (!state.fetch(at, word)) {
      return false;
    }
    if (isUnconditionalJump(word)) {
      return target <= at + 4u;
    }
    if (endsBlock(word)) {
      return target <= at;
    }
  }
  return true;
}

// Instructions a block may repeat in landing pads.
constexpr std::size_t kMaxPads = 512;

// Whether `landing` joins the straight line at its instruction.
bool joinsStraightLine(const ScannedBlock &block, const Landing &landing) {
  const ScannedInstruction &at = block.code[landing.index];
  const std::uint32_t inFlight = bit(landing.inFlight) | bit(block.inFlightInto(landing.index));
  return !at.delaySlot && (loadDelayConflicts(at.word) & inFlight) == 0;
}

// Appends the words from the end of `block.code` through the next instruction that leaves the block: an unconditional
// jump's delay slot, or an instruction that ends the block by itself.
Refusal readSegment(const ExecutorState &state, ScannedBlock &block, std::size_t maxInstructions) {
  const bool continues = !block.code.empty();
  bool inDelaySlot = false;
  bool endAfterNext = false;
  for (bool first = true;; first = false) {
    if (block.code.size() >= maxInstructions) {
      return Refusal::TooLong;
    }
    const std::uint32_t bytes = static_cast<std::uint32_t>(block.code.size() * 4u);
    const std::uint32_t at = block.pc + bytes;
    if (block.ramBegin + bytes >= kMainRamBytes || physical(at) >= kRamMirrorSpan) {
      return Refusal::CrossesRamEnd;
    }
    std::uint32_t word = 0;
    state.fetch(at, word);
    block.code.push_back({at, word, inDelaySlot, false, false, first && continues});
    if (inDelaySlot) {
      if (isBranchOrJump(word)) {
        return Refusal::BranchInDelaySlot;
      }
      if (primaryOpcode(word) == kSpecial && (functField(word) == kSyscall || functField(word) == kBreak)) {
        return Refusal::ExceptionInDelaySlot;
      }
    }
    if (endAfterNext) {
      return Refusal::None;
    }
    if (isUnconditionalJump(word)) {
      endAfterNext = true;
    } else if (endsBlock(word) || leavesEngine(word)) {
      return Refusal::None;
    }
    inDelaySlot = isBranchOrJump(word);
  }
}

// Marks the in-block branches and their targets and lists the landing pads. False when one of them runs past the
// words read so far.
bool resolveLandings(const ExecutorState &state, ScannedBlock &block) {
  block.pads.clear();
  bool complete = true;
  const auto land = [&](const Landing &landing) {
    if (landing.index >= block.code.size()) {
      complete = false;
    } else if (joinsStraightLine(block, landing)) {
      block.code[landing.index].target = true;
    } else if (block.padOf(landing) < 0) {
      block.pads.push_back(landing);
    }
  };
  for (std::size_t i = 0; i + 1 < block.code.size(); ++i) {
    ScannedInstruction &branch = block.code[i];
    if (!isConditionalBranch(branch.word) || isUnconditionalJump(branch.word)) {
      continue;
    }
    const std::uint32_t target = branchTarget(branch.pc, branch.word);
    branch.takenStays = interpreterStays(state, block.pc, branch.pc, target);
    if (branch.takenStays && !endsBlock(block.code[i + 1].word)) {
      land({(target - block.pc) >> 2, delayedLoadTarget(block.code[i + 1].word)});
    }
  }
  // Where each pad goes on; a pad's branch takes the straight line's own taken side.
  for (std::size_t p = 0; complete && p < block.pads.size() && p <= kMaxPads; ++p) {
    std::size_t last = block.pads[p].index;
    const std::uint32_t word = block.code[last].word;
    if (isUnconditionalJump(word)) {
      continue;
    }
    if (isBranchOrJump(word)) {
      ++last;
    }
    const std::uint32_t leaving = block.code[last].word;
    if (!endsBlock(leaving) && !leavesEngine(leaving)) {
      land({last + 1u, delayedLoadTarget(leaving)});
    }
  }
  return complete;
}

} // namespace

const char *refusalName(Refusal refusal) {
  switch (refusal) {
  case Refusal::None:
    return "none";
  case Refusal::NotMainRam:
    return "not_main_ram";
  case Refusal::CrossesRamEnd:
    return "crosses_ram_end";
  case Refusal::TooLong:
    return "too_long";
  case Refusal::BranchInDelaySlot:
    return "branch_in_delay_slot";
  case Refusal::ExceptionInDelaySlot:
    return "exception_in_delay_slot";
  case Refusal::PendingLoadAtEntry:
    return "pending_load_at_entry";
  case Refusal::StoreObserverArmed:
    return "store_observer_armed";
  case Refusal::CodeMemoryBusy:
    return "code_memory_busy";
  case Refusal::Count:
    break;
  }
  return "?";
}

long ScannedBlock::indexOf(std::uint32_t guestPc) const {
  if (guestPc < pc || ((guestPc - pc) & 3u) != 0) {
    return -1;
  }
  const std::uint32_t index = (guestPc - pc) >> 2;
  return index < code.size() ? static_cast<long>(index) : -1;
}

long ScannedBlock::padOf(const Landing &landing) const {
  const auto found = std::find(pads.begin(), pads.end(), landing);
  return found == pads.end() ? -1 : static_cast<long>(found - pads.begin());
}

std::uint32_t ScannedBlock::inFlightInto(std::size_t index) const {
  return index == 0 || code[index].afterEnd ? 0u : delayedLoadTarget(code[index - 1u].word);
}

std::uint32_t loadDelayConflicts(std::uint32_t instruction) {
  return gprReads(instruction) | bit(immediateGprWrite(instruction)) | bit(delayedLoadTarget(instruction));
}

ScannedBlock scanBlock(const ExecutorState &state, std::uint32_t pc, std::size_t maxInstructions) {
  ScannedBlock block;
  block.pc = pc;
  const std::uint32_t phys = physical(pc);
  if ((pc & 3u) != 0 || phys >= kRamMirrorSpan) {
    block.refusal = Refusal::NotMainRam;
    return block;
  }
  block.ramBegin = phys & (kMainRamBytes - 1u);
  do {
    block.refusal = readSegment(state, block, maxInstructions);
    if (block.refusal != Refusal::None) {
      return block;
    }
  } while (!resolveLandings(state, block));
  if (block.pads.size() > kMaxPads) {
    block.refusal = Refusal::TooLong;
  }
  block.ramEnd = block.ramBegin + static_cast<std::uint32_t>(block.code.size() * 4u);
  return block;
}

} // namespace psx::cpu::recompiler
