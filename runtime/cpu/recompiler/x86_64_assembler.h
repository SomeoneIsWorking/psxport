// x86_64_assembler.h — the x86-64 instruction encoder the x86-64 backend assembles one block with.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace psx::cpu::recompiler::x86_64 {

enum Reg : std::uint8_t {
  kRax = 0,
  kRcx = 1,
  kRdx = 2,
  kRbx = 3,
  kRsp = 4,
  kRbp = 5,
  kRsi = 6,
  kRdi = 7,
  kR8 = 8,
  kR9 = 9,
  kR10 = 10,
  kR11 = 11,
  kR12 = 12,
  kR13 = 13,
  kR14 = 14,
  kR15 = 15,
};

enum Cond : std::uint8_t {
  kB = 0x2,  // unsigned below
  kAe = 0x3, // unsigned above or equal
  kE = 0x4,
  kNe = 0x5,
  kL = 0xC,
  kGe = 0xD,
  kLe = 0xE,
  kG = 0xF,
};

enum class Alu : std::uint8_t {
  Add = 0,
  Or = 1,
  And = 4,
  Sub = 5,
  Xor = 6,
  Cmp = 7,
};

enum Shift : std::uint8_t {
  kShl = 4,
  kShr = 5,
  kSar = 7,
};

// A position in the block, bound once; jumps to it before binding are patched at bind.
struct Label {
  long position = -1;
  std::vector<std::size_t> uses; // offsets of rel32 fields
};

// The encodings one block needs, over a growing byte buffer. `32` forms write the low 32 bits and zero the rest.
// Memory operands are [base + disp32] or [base + index * scale]; every one carries an explicit displacement.
class Assembler {
public:
  [[nodiscard]] const std::vector<std::uint8_t> &bytes() const {
    return bytes_;
  }
  [[nodiscard]] std::size_t size() const {
    return bytes_.size();
  }

  // ---- Labels and control flow ----
  void bind(Label &label) {
    label.position = static_cast<long>(bytes_.size());
    for (std::size_t use : label.uses) {
      patchRel(use, label.position);
    }
    label.uses.clear();
  }
  void jmp(Label &label) {
    byte(0xE9);
    rel(label);
  }
  void jcc(Cond cond, Label &label) {
    byte(0x0F);
    byte(0x80 | cond);
    rel(label);
  }
  // JMP to the next instruction: a link site, repointed later.
  void jmpNext() {
    byte(0xE9);
    imm32(0);
  }
  void callMem(Reg base, std::int32_t disp) {
    rex(false, 0, 0, base);
    byte(0xFF);
    mem(2, base, disp);
  }
  void ret() {
    byte(0xC3);
  }
  void push(Reg reg) {
    rex(false, 0, 0, reg);
    byte(0x50 | (reg & 7));
  }
  void pop(Reg reg) {
    rex(false, 0, 0, reg);
    byte(0x58 | (reg & 7));
  }

  // ---- Moves ----
  void mov32(Reg dst, Reg src) {
    rex(false, src, 0, dst);
    byte(0x89);
    direct(src, dst);
  }
  void mov64(Reg dst, Reg src) {
    rex(true, src, 0, dst);
    byte(0x89);
    direct(src, dst);
  }
  void movImm32(Reg dst, std::uint32_t value) {
    rex(false, 0, 0, dst);
    byte(0xB8 | (dst & 7));
    imm32(value);
  }
  void load32(Reg dst, Reg base, std::int32_t disp) {
    rex(false, dst, 0, base);
    byte(0x8B);
    mem(dst, base, disp);
  }
  void store32(Reg base, std::int32_t disp, Reg src) {
    rex(false, src, 0, base);
    byte(0x89);
    mem(src, base, disp);
  }
  void load64(Reg dst, Reg base, std::int32_t disp) {
    rex(true, dst, 0, base);
    byte(0x8B);
    mem(dst, base, disp);
  }
  void store64(Reg base, std::int32_t disp, Reg src) {
    rex(true, src, 0, base);
    byte(0x89);
    mem(src, base, disp);
  }
  // MOV dword [base + disp], imm32.
  void storeImm32(Reg base, std::int32_t disp, std::uint32_t value) {
    rex(false, 0, 0, base);
    byte(0xC7);
    mem(0, base, disp);
    imm32(value);
  }
  // MOV qword [base + disp], sign-extended imm32.
  void storeImm64(Reg base, std::int32_t disp, std::int32_t value) {
    rex(true, 0, 0, base);
    byte(0xC7);
    mem(0, base, disp);
    imm32(static_cast<std::uint32_t>(value));
  }
  // MOVZX r32, byte [base + disp].
  void loadU8(Reg dst, Reg base, std::int32_t disp) {
    rex(false, dst, 0, base);
    byte(0x0F);
    byte(0xB6);
    mem(dst, base, disp);
  }
  // Indexed loads [base + index]: 8B (dword), 0F B6/BE (byte), 0F B7/BF (word).
  void loadIndexed32(Reg dst, Reg base, Reg index) {
    rex(false, dst, index, base);
    byte(0x8B);
    sib(dst, base, index, 0);
  }
  void loadIndexedU8(Reg dst, Reg base, Reg index) {
    indexed2(0xB6, dst, base, index);
  }
  void loadIndexedS8(Reg dst, Reg base, Reg index) {
    indexed2(0xBE, dst, base, index);
  }
  void loadIndexedU16(Reg dst, Reg base, Reg index) {
    indexed2(0xB7, dst, base, index);
  }
  void loadIndexedS16(Reg dst, Reg base, Reg index) {
    indexed2(0xBF, dst, base, index);
  }
  // MOV r64, [base + index * 8].
  void loadIndexed64Scaled8(Reg dst, Reg base, Reg index) {
    rex(true, dst, index, base);
    byte(0x8B);
    sib(dst, base, index, 3);
  }
  // MOVSXD r64, r32.
  void movsxd(Reg dst, Reg src) {
    rex(true, dst, 0, src);
    byte(0x63);
    direct(dst, src);
  }
  // MOVZX r32, r8 (the low byte of `src`).
  void movzx8(Reg dst, Reg src) {
    rexByte(dst, src);
    byte(0x0F);
    byte(0xB6);
    direct(dst, src);
  }

  // ---- Arithmetic ----
  void alu32(Alu op, Reg dst, Reg src) {
    rex(false, src, 0, dst);
    byte(static_cast<std::uint8_t>(static_cast<std::uint8_t>(op) << 3 | 1));
    direct(src, dst);
  }
  void alu64(Alu op, Reg dst, Reg src) {
    rex(true, src, 0, dst);
    byte(static_cast<std::uint8_t>(static_cast<std::uint8_t>(op) << 3 | 1));
    direct(src, dst);
  }
  void aluImm32(Alu op, Reg dst, std::uint32_t value) {
    rex(false, 0, 0, dst);
    byte(0x81);
    direct(static_cast<std::uint8_t>(op), dst);
    imm32(value);
  }
  void aluImm64(Alu op, Reg dst, std::int32_t value) {
    rex(true, 0, 0, dst);
    byte(0x81);
    direct(static_cast<std::uint8_t>(op), dst);
    imm32(static_cast<std::uint32_t>(value));
  }
  // CMP r64, qword [base + disp].
  void cmp64Mem(Reg reg, Reg base, std::int32_t disp) {
    rex(true, reg, 0, base);
    byte(0x3B);
    mem(reg, base, disp);
  }
  // ADD qword [base + disp], r64.
  void add64ToMem(Reg base, std::int32_t disp, Reg src) {
    rex(true, src, 0, base);
    byte(0x01);
    mem(src, base, disp);
  }
  // ADD qword [base + disp], imm8.
  void add64MemImm8(Reg base, std::int32_t disp, std::int8_t value) {
    rex(true, 0, 0, base);
    byte(0x83);
    mem(0, base, disp);
    byte(static_cast<std::uint8_t>(value));
  }
  void test32(Reg a, Reg b) {
    rex(false, b, 0, a);
    byte(0x85);
    direct(b, a);
  }
  void test64(Reg a, Reg b) {
    rex(true, b, 0, a);
    byte(0x85);
    direct(b, a);
  }
  void testImm32(Reg reg, std::uint32_t value) {
    rex(false, 0, 0, reg);
    byte(0xF7);
    direct(0, reg);
    imm32(value);
  }
  void shiftImm32(Shift op, Reg reg, std::uint8_t count) {
    rex(false, 0, 0, reg);
    byte(0xC1);
    direct(op, reg);
    byte(count);
  }
  void shiftImm64(Shift op, Reg reg, std::uint8_t count) {
    rex(true, 0, 0, reg);
    byte(0xC1);
    direct(op, reg);
    byte(count);
  }
  // Shift by CL (masked to 5 bits for 32-bit, 6 for 64-bit, as the hardware does).
  void shiftCl32(Shift op, Reg reg) {
    rex(false, 0, 0, reg);
    byte(0xD3);
    direct(op, reg);
  }
  void shiftCl64(Shift op, Reg reg) {
    rex(true, 0, 0, reg);
    byte(0xD3);
    direct(op, reg);
  }
  void not32(Reg reg) {
    rex(false, 0, 0, reg);
    byte(0xF7);
    direct(2, reg);
  }
  void imul64(Reg dst, Reg src) {
    rex(true, dst, 0, src);
    byte(0x0F);
    byte(0xAF);
    direct(dst, src);
  }
  // SETcc r8 then MOVZX r32, r8: `dst` = cond ? 1 : 0.
  void setcc32(Cond cond, Reg dst) {
    rexByte(0, dst);
    byte(0x0F);
    byte(0x90 | cond);
    direct(0, dst);
    movzx8(dst, dst);
  }
  void cmov32(Cond cond, Reg dst, Reg src) {
    rex(false, dst, 0, src);
    byte(0x0F);
    byte(0x40 | cond);
    direct(dst, src);
  }

  // The rel32 of the JMP at `site` pointed at `target`.
  static void pointJump(std::uint8_t *site, const void *target) {
    const auto delta =
        static_cast<std::int32_t>(reinterpret_cast<std::intptr_t>(target) - reinterpret_cast<std::intptr_t>(site + 5));
    std::memcpy(site + 1, &delta, sizeof(delta));
  }

private:
  void byte(std::uint8_t value) {
    bytes_.push_back(value);
  }
  void imm32(std::uint32_t value) {
    for (int i = 0; i < 4; ++i) {
      byte(static_cast<std::uint8_t>(value >> (8 * i)));
    }
  }
  // REX when any operand is r8-r15 or the operation is 64-bit.
  void rex(bool wide, std::uint8_t reg, std::uint8_t index, std::uint8_t base) {
    const std::uint8_t value =
        static_cast<std::uint8_t>(0x40 | (wide ? 8 : 0) | ((reg & 8) >> 1) | ((index & 8) >> 2) | ((base & 8) >> 3));
    if (value != 0x40) {
      byte(value);
    }
  }
  // A byte-register operand: always REX, so 4-7 name SPL..DIL rather than AH..BH.
  void rexByte(std::uint8_t reg, std::uint8_t rm) {
    byte(static_cast<std::uint8_t>(0x40 | ((reg & 8) >> 1) | ((rm & 8) >> 3)));
  }
  void direct(std::uint8_t reg, std::uint8_t rm) {
    byte(static_cast<std::uint8_t>(0xC0 | ((reg & 7) << 3) | (rm & 7)));
  }
  // [base + disp32]; RSP and R12 need a SIB byte.
  void mem(std::uint8_t reg, std::uint8_t base, std::int32_t disp) {
    byte(static_cast<std::uint8_t>(0x80 | ((reg & 7) << 3) | (base & 7)));
    if ((base & 7) == 4) {
      byte(0x24);
    }
    imm32(static_cast<std::uint32_t>(disp));
  }
  // [base + index << scale + disp8 0]; the disp8 form also serves RBP and R13 as base. Index is never RSP.
  void sib(std::uint8_t reg, std::uint8_t base, std::uint8_t index, std::uint8_t scale) {
    byte(static_cast<std::uint8_t>(0x44 | ((reg & 7) << 3)));
    byte(static_cast<std::uint8_t>((scale << 6) | ((index & 7) << 3) | (base & 7)));
    byte(0);
  }
  void indexed2(std::uint8_t opcode, Reg dst, Reg base, Reg index) {
    rex(false, dst, index, base);
    byte(0x0F);
    byte(opcode);
    sib(dst, base, index, 0);
  }
  void rel(Label &label) {
    const std::size_t at = bytes_.size();
    imm32(0);
    if (label.position >= 0) {
      patchRel(at, label.position);
    } else {
      label.uses.push_back(at);
    }
  }
  void patchRel(std::size_t at, long target) {
    const auto delta = static_cast<std::int32_t>(target - static_cast<long>(at + 4));
    std::memcpy(&bytes_[at], &delta, sizeof(delta));
  }

  std::vector<std::uint8_t> bytes_;
};

} // namespace psx::cpu::recompiler::x86_64
