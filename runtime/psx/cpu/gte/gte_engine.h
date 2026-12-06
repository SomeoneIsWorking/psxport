// gte_engine.h — the GTE's register ports and commands over one register file, bit for bit as the console.
#pragma once

#include "gte_registers.h"
#include "gte_state.h"

#include <array>
#include <cstdint>

namespace psx::cpu {

class GteEngine {
public:
  explicit GteEngine(GteRegs &regs) : regs_(regs) {}

  // The ports MFC2/MTC2/CFC2/CTC2 reach: masks, sign extension, the SXYP push, IRGB/ORGB and LZCR.
  [[nodiscard]] std::uint32_t readData(std::uint32_t reg) const {
    const std::uint32_t *data = regs_.REG;
    switch (reg & 0x1F) {
    case gte::kVz0:
    case gte::kVz1:
    case gte::kVz2:
    case gte::kIr0:
    case gte::kIr1:
    case gte::kIr2:
    case gte::kIr3:
      return signExtend16(data[reg & 0x1F]);
    case gte::kOtz:
    case gte::kSz0:
    case gte::kSz1:
    case gte::kSz2:
    case gte::kSz3:
      return static_cast<std::uint16_t>(data[reg & 0x1F]);
    case gte::kIrgb:
    case gte::kOrgb:
      return saturate5(static_cast<std::int16_t>(ir(1) >> 7)) |
             (static_cast<std::uint32_t>(saturate5(static_cast<std::int16_t>(ir(2) >> 7))) << 5) |
             (static_cast<std::uint32_t>(saturate5(static_cast<std::int16_t>(ir(3) >> 7))) << 10);
    default:
      return data[reg & 0x1F];
    }
  }
  void writeData(std::uint32_t reg, std::uint32_t value);
  [[nodiscard]] std::uint32_t readControl(std::uint32_t reg) const;
  void writeControl(std::uint32_t reg, std::uint32_t value);

  // One COP2 command; FLAG starts clear and ends with its summary bit. Each projection also pushes its
  // unrounded place into `GteRegs::places`.
  void execute(std::uint32_t instruction);

private:
  struct Fields {
    std::uint32_t sf;
    std::uint32_t mx;
    std::uint32_t v;
    std::uint32_t cv;
    bool lm;
  };

  static std::uint32_t signExtend16(std::uint32_t word) {
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(word)));
  }
  static std::uint8_t saturate5(std::int16_t value) {
    return value < 0 ? 0 : (value > 0x1F ? 0x1F : static_cast<std::uint8_t>(value));
  }

  std::uint32_t *dr() {
    return regs_.REG;
  }
  std::uint32_t *cr() {
    return regs_.REG + 32;
  }
  [[nodiscard]] std::int16_t ir(unsigned i) const {
    return static_cast<std::int16_t>(regs_.REG[gte::kIr0 + i]);
  }
  void setIr(unsigned i, std::int32_t value) {
    regs_.REG[gte::kIr0 + i] = static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(value)));
  }
  [[nodiscard]] std::int32_t mac(unsigned i) const {
    return static_cast<std::int32_t>(regs_.REG[gte::kMac0 + i]);
  }
  void setMac(unsigned i, std::int64_t value) {
    regs_.REG[gte::kMac0 + i] = static_cast<std::uint32_t>(value);
  }
  [[nodiscard]] std::uint16_t z(unsigned i) const {
    return static_cast<std::uint16_t>(regs_.REG[gte::kSz0 + i]);
  }
  [[nodiscard]] std::int16_t vector(unsigned v, unsigned element) const;
  [[nodiscard]] std::uint8_t colour(unsigned shift) const {
    return static_cast<std::uint8_t>(regs_.REG[gte::kRgbc] >> shift);
  }

  [[nodiscard]] std::array<std::int32_t, 3> matrixRow(std::uint32_t mx, unsigned i) const;
  [[nodiscard]] std::array<std::int64_t, 3> rowProducts(const std::array<std::int32_t, 3> &row, unsigned v) const;
  std::int64_t accumulate(unsigned which, std::int64_t value);
  std::int64_t checkMac0(std::int64_t value);
  std::int16_t saturateIr(unsigned which, std::int32_t value, bool lm);
  std::uint8_t saturateColour(unsigned which, std::int32_t value);
  std::int32_t saturateZ(std::int32_t value, bool chained);
  std::int32_t saturateScreen(unsigned which, std::int32_t value);
  std::int32_t saturateIr0(std::int32_t value);
  void macToIr(bool lm);
  void macToColourFifo();
  void pushScreenFifo();
  void multiplyMatrixByVector(std::uint32_t mx, std::uint32_t v, std::uint32_t cv, std::uint32_t sf, bool lm);
  void projectVertex(unsigned v, const Fields &fields, bool cueDepth);
  void colourMatrixLight(const Fields &fields, unsigned v);
  void colourColour(const Fields &fields);
  void cueTowardFar(const Fields &fields, const std::array<std::int64_t, 3> &start);
  void depthCueLight(const Fields &fields);
  void depthCue(const Fields &fields, std::uint32_t rgb);

  void normalClip();
  void averageZ(std::int64_t factor, std::uint64_t sum);
  void outerProduct(const Fields &fields);
  void square(const Fields &fields);
  void generalPurpose(const Fields &fields, bool accumulateMac);

  GteRegs &regs_;
  std::uint32_t flags_ = 0;
};

} // namespace psx::cpu
