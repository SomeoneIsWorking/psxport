#include "x86_64_translator.h"

#include "guest_memory_map.h"
#include "jit_context.h"
#include "load_arrival.h"
#include "r3000.h"
#include "r3000_decode.h"
#include "vertex_places.h"
#include "x86_64_assembler.h"

#include <cstddef>
#include <cstring>
#include <deque>
#include <vector>

namespace psx::cpu::recompiler {
namespace {

using namespace x86_64;

static_assert(offsetof(R3000, hi) == kHiOffset && offsetof(R3000, lo) == kLoOffset, "R3000 register file layout");

// Pinned host registers, all callee-saved under System V so helper calls keep them.
constexpr Reg kCtx = kRbx;    // JitContext *
constexpr Reg kGpr = kRbp;    // Core::r
constexpr Reg kExec = kR12;   // executed instructions, synced at labels and exits
constexpr Reg kHeld = kR13;   // a delayed load's value until it lands
constexpr Reg kCond = kR14;   // the taken flag of the branch whose delay slot runs
constexpr Reg kTarget = kR15; // the target of JR/JALR
// The frame below the six saved registers: the inline loads' memory-access count at [rsp].
constexpr std::int32_t kFrameBytes = 24;
constexpr std::int32_t kMemAccSlot = 0;
// Scratch: the effective address, region offset and base, and the vertex-place slot.
constexpr Reg kAddr = kR8;
constexpr Reg kOffset = kR9;
constexpr Reg kBase = kR10;
constexpr Reg kSlot = kR11;
// Helper arguments (System V): rdi is the context, then esi, edx, ecx; the result is eax.
constexpr Reg kArg1 = kRsi;
constexpr Reg kArg2 = kRdx;
constexpr Reg kArg3 = kRcx;

#define CTX(field) static_cast<std::int32_t>(offsetof(JitContext, field))

class Translator {
public:
  explicit Translator(const ScannedBlock &block)
      : block_(block), labels_(block.code.size()), padLabels_(block.pads.size()) {}

  void translate() {
    prologue();
    a.bind(start_);
    for (std::size_t i = 0; i < block_.code.size(); ++i) {
      if (block_.code[i].afterEnd) {
        k_ = 0; // reached by a jump alone
      }
      instruction(i, block_.inFlightInto(i), block_.code[i].delaySlot, block_.code[i].target ? &labels_[i] : nullptr);
    }
    for (std::size_t p = 0; p < block_.pads.size(); ++p) {
      pad(p);
    }
    for (Stub &s : stubs_) {
      a.bind(s.label);
      exitSequence(s.exit, s.pc, s.k, s.pendingReg);
    }
    epilogue();
    linkedEntry();
  }

  Assembler a;
  [[nodiscard]] std::size_t linkedEntryOffset() const {
    return static_cast<std::size_t>(linked_.position);
  }
  struct SiteOffset {
    std::uint32_t pc = 0;
    std::size_t offset = 0;
  };
  std::vector<SiteOffset> sites_;

private:
  struct Terminal {
    bool ends = false;
    JitExit exit = JitExit::Entry;
    std::uint32_t pc = 0;
  };
  struct Stub {
    Label label;
    JitExit exit = JitExit::Entry;
    std::uint32_t pc = 0;
    std::uint32_t k = 0;
    std::uint32_t pendingReg = 0;
  };

  // ---- Flow ----

  // Instruction `i` with a load to `inFlight` still in flight, as a delay slot or not; `label` is bound where jumps
  // join it. False when the flow does not go on to the next instruction.
  bool instruction(std::size_t i, std::uint32_t inFlight, bool delaySlot, Label *label) {
    const ScannedInstruction &ins = block_.code[i];
    const Arrival arrival = arrivalAt(inFlight, ins.word);
    if (arrival == Arrival::LandBefore) {
      storeGpr(kHeld, inFlight);
    }
    if (label != nullptr) {
      syncExecuted();
      a.bind(*label);
    }
    ++k_;
    const Terminal terminal = body(ins, arrival);
    if (arrival == Arrival::Hold && immediateGprWrite(ins.word) != inFlight) {
      storeGpr(kHeld, inFlight);
    }
    if (delayedLoadTarget(ins.word) != 0) {
      a.mov32(kHeld, kRax);
    }
    if (isStoreWord(ins.word) && !delaySlot) {
      a.test32(kRax, kRax);
      a.jcc(kNe, stub(JitExit::Resume, ins.pc + 4u, 0));
    }
    if (terminal.ends && terminal.exit != JitExit::Entry) {
      exitTo(terminal.exit, terminal.pc, 0); // a fault leaves at once, delay slot or not
      return false;
    }
    if (delaySlot) {
      const ScannedInstruction &branch = block_.code[i - 1u];
      edges(branch, ins);
      return !isUnconditionalJump(branch.word) && !endsBlock(ins.word);
    }
    if (terminal.ends) {
      exitTo(terminal.exit, terminal.pc, 0);
      return false;
    }
    return true;
  }

  // A landing's own copy of its instruction (and of a branch's delay slot), then on to the next landing.
  void pad(std::size_t p) {
    std::size_t i = block_.pads[p].index;
    k_ = 0;
    a.bind(padLabels_[p]);
    bool goesOn = instruction(i, block_.pads[p].inFlight, false, nullptr);
    if (goesOn && isBranchOrJump(block_.code[i].word)) {
      ++i;
      goesOn = instruction(i, 0, true, nullptr);
    }
    if (goesOn) {
      jumpTo({i + 1u, delayedLoadTarget(block_.code[i].word)});
    }
  }

  // Jumps to `landing` inside the block, counting the instructions run so far.
  void jumpTo(const Landing &landing) {
    const long pad = block_.padOf(landing);
    if (pad < 0) {
      storeGpr(kHeld, landing.inFlight);
    }
    a.aluImm64(Alu::Add, kExec, static_cast<std::int32_t>(k_));
    a.jmp(pad < 0 ? labels_[landing.index] : padLabels_[static_cast<std::size_t>(pad)]);
  }

  // ---- Frame ----

  void prologue() {
    a.push(kRbx);
    a.push(kRbp);
    a.push(kR12);
    a.push(kR13);
    a.push(kR14);
    a.push(kR15);
    a.aluImm64(Alu::Sub, kRsp, kFrameBytes); // 16-byte aligned for helper calls
    a.mov64(kCtx, kRdi);
    a.load64(kGpr, kCtx, CTX(gpr));
    a.load64(kRax, kCtx, CTX(executed));
    a.load64(kExec, kRax, 0);
    a.storeImm64(kRsp, kMemAccSlot, 0);
  }

  // eax holds the exit code and ctx->exitPc the exit pc.
  void epilogue() {
    a.bind(exit_);
    a.load64(kRcx, kCtx, CTX(executed));
    a.store64(kRcx, 0, kExec);
    a.load64(kRcx, kCtx, CTX(memoryAccesses));
    a.load64(kRdx, kRsp, kMemAccSlot);
    a.add64ToMem(kRcx, 0, kRdx);
    a.aluImm64(Alu::Add, kRsp, kFrameBytes);
    a.pop(kR15);
    a.pop(kR14);
    a.pop(kR13);
    a.pop(kR12);
    a.pop(kRbp);
    a.pop(kRbx);
    a.ret();
  }

  // ---- Exits ----

  void syncExecuted() {
    if (k_ != 0) {
      a.aluImm64(Alu::Add, kExec, static_cast<std::int32_t>(k_));
      k_ = 0;
    }
  }

  void exitSequence(JitExit exit, std::uint32_t pc, std::uint32_t k, std::uint32_t pendingReg) {
    if (pendingReg != 0) {
      a.storeImm32(kCtx, CTX(pendingReg), pendingReg);
      a.store32(kCtx, CTX(pendingValue), kHeld);
    }
    if (k != 0) {
      a.aluImm64(Alu::Add, kExec, static_cast<std::int32_t>(k));
    }
    if (exit == JitExit::Entry && pendingReg == 0) {
      // A link site: this jump to the next instruction is repointed at the target's linked entry once both are
      // translated.
      sites_.push_back({pc, a.size()});
      a.jmpNext();
      a.storeImm32(kCtx, CTX(linkSite), static_cast<std::uint32_t>(sites_.size()));
    }
    a.storeImm32(kCtx, CTX(exitPc), pc);
    a.movImm32(kRax, static_cast<std::uint32_t>(exit));
    a.jmp(exit_);
  }

  // Entered by a linked exit of another block, in its frame and with its pinned registers: the checks the dispatcher
  // makes between blocks (budget, stop, interrupt), then the executor's own block entry; any of them leaves for the
  // dispatcher exactly as an unlinked exit to this block would.
  void linkedEntry() {
    Label leave;
    a.bind(linked_);
    a.load64(kRax, kCtx, CTX(executed));
    a.store64(kRax, 0, kExec);
    a.cmp64Mem(kExec, kCtx, CTX(segmentEnd));
    a.jcc(kAe, leave);
    a.load64(kRax, kCtx, CTX(stop));
    a.loadU8(kRax, kRax, 0);
    a.test32(kRax, kRax);
    a.jcc(kNe, leave);
    a.load64(kRax, kCtx, CTX(checkInterrupt));
    a.loadU8(kRax, kRax, 0);
    a.test32(kRax, kRax);
    a.jcc(kNe, leave);
    a.movImm32(kArg1, block_.pc);
    callHelper(kHelperEnterLinked);
    a.test32(kRax, kRax);
    a.jcc(kE, start_);
    a.aluImm32(Alu::Cmp, kRax, 1);
    a.jcc(kNe, leave);
    a.store32(kCtx, CTX(entered), kRax);
    a.bind(leave);
    a.storeImm32(kCtx, CTX(exitPc), block_.pc);
    a.movImm32(kRax, static_cast<std::uint32_t>(JitExit::Entry));
    a.jmp(exit_);
  }

  // An exit on the straight path at the current count.
  void exitTo(JitExit exit, std::uint32_t pc, std::uint32_t pendingReg) {
    exitSequence(exit, pc, k_, pendingReg);
  }

  // An out-of-line exit at the current count, taken by a jump to the returned label.
  Label &stub(JitExit exit, std::uint32_t pc, std::uint32_t pendingReg) {
    stubs_.push_back({{}, exit, pc, k_, pendingReg});
    return stubs_.back().label;
  }

  // ---- Guest registers ----

  void loadGpr(Reg r, std::uint32_t reg) {
    if (reg == 0) {
      a.movImm32(r, 0);
    } else {
      a.load32(r, kGpr, static_cast<std::int32_t>(reg * 4u));
    }
  }
  void storeGpr(Reg r, std::uint32_t reg) {
    if (reg != 0) {
      a.store32(kGpr, static_cast<std::int32_t>(reg * 4u), r);
    }
  }

  // The effective address of a load or store into kAddr.
  void effectiveAddress(const ScannedInstruction &ins) {
    loadGpr(kAddr, rsField(ins.word));
    if (const std::uint32_t offset = signedImmediate(ins.word); offset != 0) {
      a.aluImm32(Alu::Add, kAddr, offset);
    }
  }

  void callHelper(Helper helper) {
    a.mov64(kRdi, kCtx);
    a.callMem(kCtx, CTX(helpers) + static_cast<std::int32_t>(helper * 8u));
  }

  // A memory helper commits guest time at a device access, so it reads the count through this instruction.
  void publishExecuted() {
    a.mov64(kOffset, kExec);
    if (k_ != 0) {
      a.aluImm64(Alu::Add, kOffset, static_cast<std::int32_t>(k_));
    }
    a.load64(kBase, kCtx, CTX(executed));
    a.store64(kBase, 0, kOffset);
  }

  // ---- Instructions ----

  // The instruction's own work. A delayed load leaves its value in eax; a store leaves the helper's self-modified
  // flag in eax.
  Terminal body(const ScannedInstruction &ins, Arrival arrival) {
    const std::uint32_t word = ins.word;
    const std::uint32_t rs = rsField(word);
    const std::uint32_t rt = rtField(word);
    const std::uint32_t rd = rdField(word);
    if (unknownInstructionFault(word) != nullptr) {
      return {true, JitExit::Fault, ins.pc};
    }
    switch (primaryOpcode(word)) {
    case kSpecial:
      return special(ins);
    case kRegimm:
      loadGpr(kAddr, rs);
      a.aluImm32(Alu::Cmp, kAddr, 0);
      a.setcc32((rt & 1u) != 0 ? kGe : kL, kCond);
      if ((rt & 0x1Eu) == 0x10u) {
        a.movImm32(kAddr, ins.pc + 8u);
        storeGpr(kAddr, kRa);
      }
      break;
    case kJ:
      break;
    case kJal:
      a.movImm32(kAddr, ins.pc + 8u);
      storeGpr(kAddr, kRa);
      break;
    case kBeq:
    case kBne:
      loadGpr(kAddr, rs);
      loadGpr(kOffset, rt);
      a.alu32(Alu::Cmp, kAddr, kOffset);
      a.setcc32(primaryOpcode(word) == kBeq ? kE : kNe, kCond);
      break;
    case kBlez:
    case kBgtz:
      loadGpr(kAddr, rs);
      a.aluImm32(Alu::Cmp, kAddr, 0);
      a.setcc32(primaryOpcode(word) == kBlez ? kLe : kG, kCond);
      break;
    case kAddi:
    case kAddiu:
      if (rt != 0) {
        loadGpr(kAddr, rs);
        a.aluImm32(Alu::Add, kAddr, signedImmediate(word));
        storeGpr(kAddr, rt);
      }
      break;
    case kSlti:
    case kSltiu:
      if (rt != 0) {
        loadGpr(kAddr, rs);
        a.aluImm32(Alu::Cmp, kAddr, signedImmediate(word));
        a.setcc32(primaryOpcode(word) == kSlti ? kL : kB, kAddr);
        storeGpr(kAddr, rt);
      }
      break;
    case kAndi:
    case kOri:
    case kXori:
      if (rt != 0) {
        loadGpr(kAddr, rs);
        const std::uint32_t op = primaryOpcode(word);
        a.aluImm32(op == kAndi ? Alu::And : op == kOri ? Alu::Or : Alu::Xor, kAddr, immediate(word));
        storeGpr(kAddr, rt);
      }
      break;
    case kLui:
      if (rt != 0) {
        a.movImm32(kAddr, immediate(word) << 16);
        storeGpr(kAddr, rt);
      }
      break;
    case kCop0:
      if (rs == kMfc || rs == kCfc) {
        if (rd < 16) {
          a.load64(kOffset, kCtx, CTX(cop0));
          a.load32(kRax, kOffset, static_cast<std::int32_t>(rd * 4u));
        } else {
          a.movImm32(kRax, 0);
        }
      } else if (rs == kMtc || rs == kCtc) {
        loadGpr(kArg2, rt);
        a.movImm32(kArg1, rd);
        callHelper(kHelperMtc0);
        if (endsBlock(word)) {
          return {true, JitExit::Entry, ins.pc + 4u};
        }
      } else {
        callHelper(kHelperRfe);
      }
      break;
    case kCop2:
      if ((word & (1u << 25)) != 0) {
        a.movImm32(kArg1, word);
        callHelper(kHelperGteCommand);
      } else if (rs == kMfc || rs == kCfc) {
        a.movImm32(kArg1, word);
        callHelper(rs == kMfc ? kHelperMfc2 : kHelperCfc2);
      } else {
        loadGpr(kArg2, rt);
        a.movImm32(kArg1, word);
        callHelper(rs == kMtc ? kHelperMtc2 : kHelperCtc2);
      }
      break;
    case kLb:
    case kLh:
    case kLw:
    case kLbu:
    case kLhu:
      load(ins);
      break;
    case kLwl:
    case kLwr:
      effectiveAddress(ins);
      a.mov32(kArg2, kAddr);
      if (arrival == Arrival::Merge) {
        a.mov32(kArg3, kHeld);
      } else {
        loadGpr(kArg3, rt);
      }
      a.movImm32(kArg1, word);
      publishExecuted();
      callHelper(kHelperLoadUnaligned);
      break;
    case kLwc2:
      effectiveAddress(ins);
      a.mov32(kArg2, kAddr);
      a.movImm32(kArg1, word);
      publishExecuted();
      callHelper(kHelperLwc2);
      break;
    case kSb:
    case kSh:
    case kSw:
    case kSwl:
    case kSwr:
    case kSwc2:
      effectiveAddress(ins);
      a.mov32(kArg3, kAddr);
      a.movImm32(kArg2, ins.pc);
      a.movImm32(kArg1, word);
      publishExecuted();
      callHelper(kHelperStore);
      break;
    default:
      return {true, JitExit::Fault, ins.pc};
    }
    return {};
  }

  Terminal special(const ScannedInstruction &ins) {
    const std::uint32_t word = ins.word;
    const std::uint32_t rs = rsField(word);
    const std::uint32_t rt = rtField(word);
    const std::uint32_t rd = rdField(word);
    const std::uint32_t shift = shamtField(word);
    const std::uint32_t funct = functField(word);
    switch (funct) {
    case kSyscall:
      return {true, JitExit::Syscall, ins.pc};
    case kBreak:
      return {true, JitExit::Break, ins.pc};
    case kJr:
      loadGpr(kTarget, rs);
      return {};
    case kJalr:
      loadGpr(kTarget, rs);
      a.movImm32(kAddr, ins.pc + 8u);
      storeGpr(kAddr, rd);
      return {};
    case kMthi:
    case kMtlo:
      loadGpr(kAddr, rs);
      a.store32(kGpr, static_cast<std::int32_t>(funct == kMthi ? kHiOffset : kLoOffset), kAddr);
      return {};
    case kMult:
    case kMultu:
      loadGpr(kAddr, rs);
      loadGpr(kOffset, rt);
      if (funct == kMult) {
        a.movsxd(kAddr, kAddr);
        a.movsxd(kOffset, kOffset);
      }
      a.imul64(kAddr, kOffset); // the low 64 bits: exact for two zero-extended 32-bit factors too
      a.store32(kGpr, static_cast<std::int32_t>(kLoOffset), kAddr);
      a.shiftImm64(kShr, kAddr, 32);
      a.store32(kGpr, static_cast<std::int32_t>(kHiOffset), kAddr);
      return {};
    case kDiv:
    case kDivu:
      loadGpr(kArg1, rs);
      loadGpr(kArg2, rt);
      callHelper(funct == kDiv ? kHelperDiv : kHelperDivu);
      return {};
    default:
      break;
    }
    if (rd == 0) {
      return {}; // every remaining form only writes rd
    }
    switch (funct) {
    case kSll:
    case kSrl:
    case kSra:
      loadGpr(kAddr, rt);
      if (shift != 0) {
        a.shiftImm32(funct == kSll ? kShl : funct == kSrl ? kShr : kSar, kAddr, static_cast<std::uint8_t>(shift));
      }
      break;
    case kSllv:
    case kSrlv:
    case kSrav:
      loadGpr(kAddr, rt);
      loadGpr(kRcx, rs);
      a.shiftCl32(funct == kSllv ? kShl : funct == kSrlv ? kShr : kSar, kAddr);
      break;
    case kMfhi:
      a.load32(kAddr, kGpr, static_cast<std::int32_t>(kHiOffset));
      break;
    case kMflo:
      a.load32(kAddr, kGpr, static_cast<std::int32_t>(kLoOffset));
      break;
    default:
      loadGpr(kAddr, rs);
      loadGpr(kOffset, rt);
      switch (funct) {
      case kAdd:
      case kAddu:
        a.alu32(Alu::Add, kAddr, kOffset);
        break;
      case kSub:
      case kSubu:
        a.alu32(Alu::Sub, kAddr, kOffset);
        break;
      case kAnd:
        a.alu32(Alu::And, kAddr, kOffset);
        break;
      case kOr:
        a.alu32(Alu::Or, kAddr, kOffset);
        break;
      case kXor:
        a.alu32(Alu::Xor, kAddr, kOffset);
        break;
      case kNor:
        a.alu32(Alu::Or, kAddr, kOffset);
        a.not32(kAddr);
        break;
      case kSlt:
        a.alu32(Alu::Cmp, kAddr, kOffset);
        a.setcc32(kL, kAddr);
        break;
      default: // kSltu
        a.alu32(Alu::Cmp, kAddr, kOffset);
        a.setcc32(kB, kAddr);
        break;
      }
      break;
    }
    storeGpr(kAddr, rd);
    return {};
  }

  // LB/LH/LW/LBU/LHU into eax. Main RAM and the scratchpad are read inline unless the vertex places would note
  // something for this load (VertexPlaces::LoadGate); every other address goes through the helper.
  void load(const ScannedInstruction &ins) {
    const std::uint32_t op = primaryOpcode(ins.word);
    const std::uint32_t rt = rtField(ins.word);
    Label slow;
    Label scratchpad;
    Label located;
    Label plain;
    Label done;
    effectiveAddress(ins);
    if (op == kLw) {
      a.testImm32(kAddr, 3u);
      a.jcc(kNe, slow);
    } else if (op == kLh || op == kLhu) {
      a.testImm32(kAddr, 1u);
      a.jcc(kNe, slow);
    }
    // kOffset: byte offset into the region at kBase; kSlot: the region word's vertex-place slot.
    a.mov32(kOffset, kAddr);
    a.aluImm32(Alu::And, kOffset, 0x1FFFFC00u);
    a.aluImm32(Alu::Cmp, kOffset, kScratchpadPhysicalBase);
    a.jcc(kE, scratchpad);
    a.testImm32(kAddr, 0x1F800000u); // outside the 8 MiB of RAM mirrors
    a.jcc(kNe, slow);
    a.mov32(kOffset, kAddr);
    a.aluImm32(Alu::And, kOffset, kMainRamBytes - 1u);
    a.load64(kBase, kCtx, CTX(ram));
    a.mov32(kSlot, kOffset);
    a.shiftImm32(kShr, kSlot, 2);
    a.jmp(located);
    a.bind(scratchpad);
    a.mov32(kOffset, kAddr);
    a.aluImm32(Alu::And, kOffset, kScratchpadBytes - 1u);
    a.load64(kBase, kCtx, CTX(scratch));
    a.mov32(kSlot, kOffset);
    a.shiftImm32(kShr, kSlot, 2);
    a.aluImm32(Alu::Add, kSlot, VertexPlaces::kScratchpadSlot);
    a.bind(located);
    a.load64(kRax, kCtx, CTX(tracking));
    a.loadU8(kRax, kRax, 0);
    a.test32(kRax, kRax);
    a.jcc(kE, plain);
    if (rt != 0) {
      a.load64(kRax, kCtx, CTX(carriedMask));
      a.load32(kRax, kRax, 0);
      a.testImm32(kRax, 1u << rt);
      a.jcc(kNe, slow);
    }
    if (op == kLw) {
      a.load64(kRax, kCtx, CTX(faceLoadMask));
      a.load32(kRax, kRax, 0);
      a.testImm32(kRax, VertexPlaces::faceLoadBit(ins.word));
      a.jcc(kNe, slow);
      if (rt != 0) {
        a.load64(kRax, kCtx, CTX(placedWords));
        a.load64(kRax, kRax, 0);
        a.test64(kRax, kRax);
        a.jcc(kE, plain);
        a.mov32(kRcx, kSlot);
        a.shiftImm32(kShr, kRcx, 6);
        a.loadIndexed64Scaled8(kRax, kRax, kRcx);
        a.mov32(kRcx, kSlot);
        a.shiftCl64(kShr, kRax);
        a.testImm32(kRax, 1u);
        a.jcc(kNe, slow);
      }
    }
    a.bind(plain);
    switch (op) {
    case kLb:
      a.loadIndexedS8(kRax, kBase, kOffset);
      break;
    case kLbu:
      a.loadIndexedU8(kRax, kBase, kOffset);
      break;
    case kLh:
      a.loadIndexedS16(kRax, kBase, kOffset);
      break;
    case kLhu:
      a.loadIndexedU16(kRax, kBase, kOffset);
      break;
    default:
      a.loadIndexed32(kRax, kBase, kOffset);
      break;
    }
    a.add64MemImm8(kRsp, kMemAccSlot, 1);
    a.jmp(done);
    a.bind(slow);
    a.mov32(kArg2, kAddr);
    a.movImm32(kArg1, ins.word);
    publishExecuted();
    callHelper(kHelperLoad);
    a.bind(done);
  }

  // ---- Branches ----

  void storePending(std::uint32_t inFlight) {
    if (inFlight != 0) {
      a.storeImm32(kCtx, CTX(pendingReg), inFlight);
      a.store32(kCtx, CTX(pendingValue), kHeld);
    }
  }

  // After the delay slot `slot` of `branch`: where the block goes next.
  void edges(const ScannedInstruction &branch, const ScannedInstruction &slot) {
    const std::uint32_t word = branch.word;
    const std::uint32_t inFlight = delayedLoadTarget(slot.word);
    const std::uint32_t fallThrough = slot.pc + 4u;
    const std::uint32_t op = primaryOpcode(word);
    if (op == kSpecial) { // JR, JALR
      storePending(inFlight);
      syncExecuted();
      a.store32(kCtx, CTX(exitPc), kTarget);
      a.movImm32(kRax, static_cast<std::uint32_t>(JitExit::Entry));
      a.jmp(exit_);
      return;
    }
    const std::uint32_t target = op == kJ || op == kJal ? (fallThrough & 0xF0000000u) | ((word & 0x03FFFFFFu) << 2)
                                                        : branch.pc + 4u + (signedImmediate(word) << 2);
    if (op == kJ || op == kJal) {
      exitTo(JitExit::Entry, target, inFlight);
      return;
    }
    if (isUnconditionalJump(word)) {
      // The always-taken forms still test their register (BLEZ with rs == rt): taken or not, the block ends.
      storePending(inFlight);
      syncExecuted();
      a.movImm32(kAddr, target);
      a.movImm32(kOffset, fallThrough);
      a.test32(kCond, kCond);
      a.cmov32(kE, kAddr, kOffset);
      a.store32(kCtx, CTX(exitPc), kAddr);
      a.movImm32(kRax, static_cast<std::uint32_t>(JitExit::Entry));
      a.jmp(exit_);
      return;
    }
    Label notTaken;
    a.test32(kCond, kCond);
    a.jcc(kE, notTaken);
    if (endsBlock(slot.word)) {
      exitTo(JitExit::Entry, target, 0);
      a.bind(notTaken);
      exitTo(JitExit::Entry, fallThrough, 0);
      return;
    }
    if (branch.takenStays) {
      // Stays in the block unless the segment's budget is spent or a stop was requested at the branch.
      a.mov64(kOffset, kExec);
      if (k_ > 1u) {
        a.aluImm64(Alu::Add, kOffset, static_cast<std::int32_t>(k_ - 1u));
      }
      a.cmp64Mem(kOffset, kCtx, CTX(segmentEnd));
      a.jcc(kAe, stub(JitExit::Entry, target, inFlight));
      a.load64(kRax, kCtx, CTX(stop));
      a.loadU8(kRax, kRax, 0);
      a.test32(kRax, kRax);
      a.jcc(kNe, stub(JitExit::Entry, target, inFlight));
      if (isStoreWord(slot.word)) {
        a.load32(kRax, kCtx, CTX(selfModified));
        a.test32(kRax, kRax);
        a.jcc(kNe, stub(JitExit::Resume, target, 0));
      }
      jumpTo({static_cast<std::size_t>(block_.indexOf(target)), inFlight});
    } else {
      exitTo(JitExit::Entry, target, inFlight);
    }
    a.bind(notTaken);
    if (isStoreWord(slot.word)) {
      a.load32(kRax, kCtx, CTX(selfModified));
      a.test32(kRax, kRax);
      a.jcc(kNe, stub(JitExit::Resume, fallThrough, 0));
    }
  }

  const ScannedBlock &block_;
  std::vector<Label> labels_;
  std::vector<Label> padLabels_;
  std::deque<Stub> stubs_;
  Label exit_;
  Label start_;
  Label linked_;
  // Instructions run since kExec was last advanced; every label is bound at 0.
  std::uint32_t k_ = 0;
};

} // namespace

LinkedCode translateX86_64(const ScannedBlock &block, CodeMemory &memory) {
  Translator translator(block);
  translator.translate();
  const std::vector<std::uint8_t> &bytes = translator.a.bytes();
  if (bytes.size() > memory.remaining()) {
    return {};
  }
  std::uint8_t *const destination = memory.cursor();
  {
    const CodeMemory::WriteScope writable(memory);
    std::memcpy(destination, bytes.data(), bytes.size());
  }
  memory.commit(bytes.size());
  LinkedCode out;
  out.code = reinterpret_cast<BlockCode>(destination);
  out.linkedEntry = destination + translator.linkedEntryOffset();
  out.sites.reserve(translator.sites_.size());
  for (const auto &site : translator.sites_) {
    out.sites.push_back({site.pc, destination + site.offset});
  }
  return out;
}

void patchLinkX86_64(CodeMemory &memory, void *site, const void *linkedEntry) {
  const CodeMemory::WriteScope writable(memory);
  Assembler::pointJump(static_cast<std::uint8_t *>(site), linkedEntry);
}

void unpatchLinkX86_64(CodeMemory &memory, void *site) {
  const CodeMemory::WriteScope writable(memory);
  auto *const jump = static_cast<std::uint8_t *>(site);
  Assembler::pointJump(jump, jump + 5);
}

} // namespace psx::cpu::recompiler
