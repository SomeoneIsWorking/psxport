// gte_engine.h — the GTE's register ports and commands over one register file, bit for bit as the console.
#pragma once

#include "gte_projection_memo.h"
#include "gte_registers.h"
#include "gte_state.h"

#include <array>
#include <bit>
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
  void writeData(std::uint32_t reg, std::uint32_t value) {
    std::uint32_t *data = dr();
    switch (reg & 0x1F) {
    case gte::kVz0:
    case gte::kVz1:
    case gte::kVz2:
    case gte::kIr0:
    case gte::kIr1:
    case gte::kIr2:
    case gte::kIr3:
      data[reg & 0x1F] = signExtend16(value);
      break;
    case gte::kOtz:
    case gte::kSz0:
    case gte::kSz1:
    case gte::kSz2:
    case gte::kSz3:
      data[reg & 0x1F] = static_cast<std::uint16_t>(value);
      break;
    case gte::kSxy2:
      data[gte::kSxy2] = value;
      data[gte::kSxyP] = value;
      break;
    case gte::kSxyP:
      data[gte::kSxyP] = value;
      pushScreenFifo();
      break;
    case gte::kIrgb:
      setIr(1, static_cast<std::int32_t>((value & 0x1F) << 7));
      setIr(2, static_cast<std::int32_t>(((value >> 5) & 0x1F) << 7));
      setIr(3, static_cast<std::int32_t>(((value >> 10) & 0x1F) << 7));
      break;
    case gte::kOrgb:
    case gte::kLzcr:
      break;
    case gte::kLzcs:
      data[gte::kLzcs] = value;
      data[gte::kLzcr] = static_cast<std::uint32_t>(std::countl_zero(value ^ (0u - (value >> 31))));
      break;
    default:
      data[reg & 0x1F] = value;
      break;
    }
  }
  [[nodiscard]] std::uint32_t readControl(std::uint32_t reg) const {
    const std::uint32_t value = regs_.REG[32 + (reg & 0x1F)];
    return isHalfControl(reg & 0x1F) ? signExtend16(value) : value;
  }
  void writeControl(std::uint32_t reg, std::uint32_t value);

  // One COP2 command; FLAG starts clear and ends with its summary bit. Each projection also pushes its
  // unrounded place into `GteRegs::places`; with a `memo`, RTPS and RTPT take a corner it holds from it.
  void execute(std::uint32_t instruction, ProjectionMemo *memo = nullptr);

  // FLAG bits that set its summary bit 31.
  static constexpr std::uint32_t kFlagErrorBits = 0x7F87E000u;
  [[nodiscard]] static constexpr bool failed(std::uint32_t flags) {
    return (flags & kFlagErrorBits) != 0;
  }
  // MAC0 as NCLIP leaves it for these SXY words, before it is cut to 32 bits.
  [[nodiscard]] static std::int64_t normalClipSum(std::uint32_t sxy0, std::uint32_t sxy1, std::uint32_t sxy2);

  // One point projected as an RTPT corner, pushing the SXY and SZ FIFOs and places as RTPT does: its SZ3, the FLAG
  // bits it raises as corner 0 or 1, and as corner 2, whose depth cue RTPT adds.
  struct Corner {
    std::uint16_t depth;
    std::uint32_t flags;
    std::uint32_t lastFlags;
  };
  Corner projectCorner(const std::array<std::int16_t, 3> &point);

private:
  struct Fields {
    std::uint32_t sf;
    std::uint32_t mx;
    std::uint32_t v;
    std::uint32_t cv;
    bool lm;
  };
  static constexpr Fields kRtptFields{.sf = 12u, .mx = 0u, .v = 0u, .cv = 0u, .lm = false};

  // The 16-bit control registers: they read back sign-extended, and CTC2 keeps the upper half they drop.
  static constexpr bool isHalfControl(std::uint32_t reg) {
    switch (reg) {
    case gte::kRotation + 4:
    case gte::kLight4:
    case gte::kLightColour + 4:
    case gte::kH:
    case gte::kDqa:
    case gte::kZsf3:
    case gte::kZsf4:
      return true;
    default:
      return false;
    }
  }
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
  // A projected corner's SZ3, SXY word and place enter their FIFOs.
  void pushCorner(std::uint16_t sz3, std::uint32_t sxy, const std::array<float, 3> &place) {
    std::uint32_t *data = dr();
    data[gte::kSz0] = z(1);
    data[gte::kSz1] = z(2);
    data[gte::kSz2] = z(3);
    data[gte::kSz3] = sz3;
    data[gte::kSxyP] = sxy;
    pushScreenFifo();
    regs_.places[0] = regs_.places[1];
    regs_.places[1] = regs_.places[2];
    regs_.places[2] = projectedPlace(place);
  }
  // A projection's place under the loaded H and screen offset.
  [[nodiscard]] GtePlace projectedPlace(const std::array<float, 3> &place) const {
    const std::uint32_t *control = regs_.REG + 32;
    constexpr float kOffsetUnit = 1.0f / static_cast<float>(1 << 16);
    return GtePlace{.x = place[0],
                    .y = place[1],
                    .z = place[2],
                    .focal = static_cast<float>(static_cast<std::uint16_t>(control[gte::kH])),
                    .centreX = static_cast<float>(static_cast<std::int32_t>(control[gte::kOfx])) * kOffsetUnit,
                    .centreY = static_cast<float>(static_cast<std::int32_t>(control[gte::kOfy])) * kOffsetUnit};
  }
  void pushScreenFifo() {
    std::uint32_t *data = dr();
    data[gte::kSxy0] = data[gte::kSxy1];
    data[gte::kSxy1] = data[gte::kSxy2];
    data[gte::kSxy2] = data[gte::kSxyP];
  }
  void multiplyMatrixByVector(std::uint32_t mx, std::uint32_t v, std::uint32_t cv, std::uint32_t sf, bool lm);
  // The projection; returns H / SZ3, which the depth cue of the last corner reads.
  std::int64_t projectVertex(unsigned v, const Fields &fields);
  // projectVertex, answered from `memo` (already given the command's inputs by useMemo) when it holds V<v>.
  std::int64_t projectVertex(unsigned v, const Fields &fields, ProjectionMemo &memo);
  // MAC0-MAC3 and IR1-IR3 as `corner`'s projection left them.
  void takeAccumulators(const ProjectionMemo::Corner &corner);
  // RTPT's three corners with `memo`.
  void projectTriple(const Fields &fields, ProjectionMemo &memo);
  // `memo` answers for what a projection under `fields` reads besides its vertex.
  void useMemo(ProjectionMemo &memo, const Fields &fields) const;
  // V<v> as the memo keys it: VX, VY and VZ.
  [[nodiscard]] std::uint64_t vertexKey(unsigned v) const;
  void cueDepth(std::int64_t hDivSz);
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
