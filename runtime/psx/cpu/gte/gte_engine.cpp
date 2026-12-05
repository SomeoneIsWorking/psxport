#include "gte_engine.h"

#include "unr_table.h"

#include <array>
#include <bit>

namespace psx::cpu {

namespace {

enum Matrix : std::uint8_t { kRotationMatrix, kLightMatrix, kColourMatrix, kGarbageMatrix };
enum AddVector : std::uint8_t { kAddTranslation, kAddBack, kAddFar, kAddNone };
inline constexpr unsigned kVectorIr = 3;
inline constexpr unsigned kOfxReg = 24;
inline constexpr unsigned kOfyReg = 25;
inline constexpr unsigned kHReg = 26;
inline constexpr unsigned kDqaReg = 27;
inline constexpr unsigned kDqbReg = 28;
inline constexpr unsigned kZsf3Reg = 29;
inline constexpr unsigned kZsf4Reg = 30;
inline constexpr unsigned kFlagReg = 31;
inline constexpr std::uint32_t kFlagErrorBits = 0x7F87E000u;
inline constexpr std::uint32_t kFlagMac0Negative = 1u << 15;
inline constexpr std::uint32_t kFlagMac0Positive = 1u << 16;
inline constexpr std::uint32_t kFlagDivide = 1u << 17;
inline constexpr std::uint32_t kFlagSz = 1u << 18;
inline constexpr std::uint32_t kFlagIr0 = 1u << 12;

// CTC2 keeps the bits a 16-bit register drops.
inline constexpr std::array<std::uint32_t, 32> kControlMask = {
    0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0x0000FFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF,
    0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0x0000FFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF,
    0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0x0000FFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF,
    0xFFFFFFFF, 0xFFFFFFFF, 0x0000FFFF, 0x0000FFFF, 0xFFFFFFFF, 0x0000FFFF, 0x0000FFFF, 0xFFFFFFFF};

std::int64_t signExtend44(std::int64_t value) {
  return static_cast<std::int64_t>(static_cast<std::uint64_t>(value) << 20) >> 20;
}

std::int64_t shiftedControl(std::uint32_t word) {
  return static_cast<std::int64_t>(
      static_cast<std::uint64_t>(static_cast<std::int64_t>(static_cast<std::int32_t>(word))) << 12);
}

std::uint8_t saturate5(std::int16_t value) {
  if (value < 0) {
    return 0;
  }
  if (value > 0x1F) {
    return 0x1F;
  }
  return static_cast<std::uint8_t>(value);
}

// SSE minss/maxss order: the second operand wins an unordered compare.
float minFloat(float a, float b) {
  return a < b ? a : b;
}
float maxFloat(float a, float b) {
  return a > b ? a : b;
}

// H / SZ3 by the UNR reciprocal, 17 bits saturated; SZ3 at or under H/2 overflows.
std::uint32_t divide(std::uint32_t dividend, std::uint32_t divisor, std::uint32_t &flags) {
  if (divisor * 2 <= dividend) {
    flags |= kFlagDivide;
    return 0x1FFFF;
  }
  const auto shift = static_cast<unsigned>(std::countl_zero(static_cast<std::uint16_t>(divisor)));
  dividend <<= shift;
  divisor <<= shift;
  const auto index = (((divisor & 0x7FFFu) + 0x40u) >> 7);
  const std::int32_t x = 0x101 + gte::kUnrTable[index];
  const std::int32_t d = ((static_cast<std::int32_t>(divisor) * -x) + 0x80) >> 8;
  const std::int32_t reciprocal = ((x * (131072 + d)) + 0x80) >> 8;
  const auto quotient = static_cast<std::uint32_t>(
      ((static_cast<std::uint64_t>(dividend) * static_cast<std::uint64_t>(reciprocal)) + 32768) >> 16);
  return quotient > 0x1FFFFu ? 0x1FFFFu : quotient;
}

} // namespace

std::int16_t GteEngine::vector(unsigned v, unsigned element) const {
  const std::uint32_t word = regs_.REG[(v * 2) + (element == 2 ? 1 : 0)];
  return static_cast<std::int16_t>(word >> (element == 1 ? 16 : 0));
}

std::uint32_t GteEngine::readData(std::uint32_t reg) const {
  const std::uint32_t *data = regs_.REG;
  switch (reg & 0x1F) {
  case 1:
  case 3:
  case 5:
  case 8:
  case 9:
  case 10:
  case 11:
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(data[reg & 0x1F])));
  case 7:
  case 16:
  case 17:
  case 18:
  case 19:
    return static_cast<std::uint16_t>(data[reg & 0x1F]);
  case 28:
  case 29:
    return saturate5(static_cast<std::int16_t>(ir(1) >> 7)) |
           (static_cast<std::uint32_t>(saturate5(static_cast<std::int16_t>(ir(2) >> 7))) << 5) |
           (static_cast<std::uint32_t>(saturate5(static_cast<std::int16_t>(ir(3) >> 7))) << 10);
  default:
    return data[reg & 0x1F];
  }
}

void GteEngine::writeData(std::uint32_t reg, std::uint32_t value) {
  std::uint32_t *data = dr();
  switch (reg & 0x1F) {
  case 1:
  case 3:
  case 5:
  case 8:
  case 9:
  case 10:
  case 11:
    data[reg & 0x1F] = static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(value)));
    break;
  case 7:
  case 16:
  case 17:
  case 18:
  case 19:
    data[reg & 0x1F] = static_cast<std::uint16_t>(value);
    break;
  case 14:
    data[14] = value;
    data[15] = value;
    break;
  case 15:
    data[15] = value;
    data[12] = data[13];
    data[13] = data[14];
    data[14] = data[15];
    break;
  case 28:
    setIr(1, static_cast<std::int32_t>((value & 0x1F) << 7));
    setIr(2, static_cast<std::int32_t>(((value >> 5) & 0x1F) << 7));
    setIr(3, static_cast<std::int32_t>(((value >> 10) & 0x1F) << 7));
    break;
  case 29:
  case 31:
    break;
  case 30:
    data[30] = value;
    data[31] = static_cast<std::uint32_t>(std::countl_zero(value ^ (0u - (value >> 31))));
    break;
  default:
    data[reg & 0x1F] = value;
    break;
  }
}

std::uint32_t GteEngine::readControl(std::uint32_t reg) const {
  const std::uint32_t value = regs_.REG[32 + (reg & 0x1F)];
  switch (reg & 0x1F) {
  case 4:
  case 12:
  case 20:
  case 26:
  case 27:
  case 29:
  case 30:
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(value)));
  default:
    return value;
  }
}

void GteEngine::writeControl(std::uint32_t reg, std::uint32_t value) {
  const unsigned which = reg & 0x1F;
  const std::uint32_t mask = kControlMask[which];
  std::uint32_t *control = cr();
  value &= mask;
  control[which] = value | (control[which] & ~mask);
  if (which == kFlagReg) {
    control[kFlagReg] = (value & 0x7FFFF000u) | ((value & kFlagErrorBits) != 0 ? (1u << 31) : 0u);
  }
}

std::int64_t GteEngine::accumulate(unsigned which, std::int64_t value) {
  if (value >= (std::int64_t{1} << 43)) {
    flags_ |= 1u << (30 - which);
  }
  if (value < -(std::int64_t{1} << 43)) {
    flags_ |= 1u << (27 - which);
  }
  return signExtend44(value);
}

// Its positive bound is one short of `accumulate`'s, as Beetle has it.
std::int64_t GteEngine::truncate44(unsigned which, std::int64_t value) {
  if (value >= 0x7FFFFFFFFFFLL) {
    flags_ |= 1u << (30 - which);
  }
  if (value < -0x80000000000LL) {
    flags_ |= 1u << (27 - which);
  }
  return signExtend44(value);
}

std::int64_t GteEngine::checkMac0(std::int64_t value) {
  if (value < -2147483648LL) {
    flags_ |= kFlagMac0Negative;
  }
  if (value > 2147483647LL) {
    flags_ |= kFlagMac0Positive;
  }
  return value;
}

std::int16_t GteEngine::saturateIr(unsigned which, std::int32_t value, bool lm) {
  const std::int32_t low = lm ? 0 : -32768;
  if (value < low) {
    flags_ |= 1u << (24 - which);
    return static_cast<std::int16_t>(low);
  }
  if (value > 32767) {
    flags_ |= 1u << (24 - which);
    return 32767;
  }
  return static_cast<std::int16_t>(value);
}

std::uint8_t GteEngine::saturateColour(unsigned which, std::int32_t value) {
  if ((value & ~0xFF) != 0) {
    flags_ |= 1u << (21 - which);
    return value < 0 ? 0 : 255;
  }
  return static_cast<std::uint8_t>(value);
}

std::int32_t GteEngine::saturateZ(std::int32_t value, bool chained) {
  if (chained) {
    if ((flags_ & kFlagMac0Negative) != 0) {
      flags_ |= kFlagSz;
      return 0;
    }
    if ((flags_ & kFlagMac0Positive) != 0) {
      flags_ |= kFlagSz;
      return 0xFFFF;
    }
  }
  if (value < 0) {
    flags_ |= kFlagSz;
    return 0;
  }
  if (value > 65535) {
    flags_ |= kFlagSz;
    return 65535;
  }
  return value;
}

std::int32_t GteEngine::saturateScreen(unsigned which, std::int32_t value) {
  if (value < -1024) {
    flags_ |= 1u << (14 - which);
    return -1024;
  }
  if (value > 1023) {
    flags_ |= 1u << (14 - which);
    return 1023;
  }
  return value;
}

std::int32_t GteEngine::saturateIr0(std::int32_t value) {
  if (value < 0) {
    flags_ |= kFlagIr0;
    return 0;
  }
  if (value > 4096) {
    flags_ |= kFlagIr0;
    return 4096;
  }
  return value;
}

void GteEngine::macToIr(bool lm) {
  setIr(1, saturateIr(0, mac(1), lm));
  setIr(2, saturateIr(1, mac(2), lm));
  setIr(3, saturateIr(2, mac(3), lm));
}

void GteEngine::macToColourFifo() {
  std::uint32_t *data = dr();
  data[20] = data[21];
  data[21] = data[22];
  data[22] = saturateColour(0, mac(1) >> 4) | (static_cast<std::uint32_t>(saturateColour(1, mac(2) >> 4)) << 8) |
             (static_cast<std::uint32_t>(saturateColour(2, mac(3) >> 4)) << 16) |
             (static_cast<std::uint32_t>(colour(24)) << 24);
}

// Row `i` of matrix `mx`; the fourth selector reads a garbage matrix of RGB, IR0 and two rotation elements.
std::array<std::int32_t, 3> GteEngine::matrixRow(std::uint32_t mx, unsigned i) const {
  const std::uint32_t *control = regs_.REG + 32;
  if (mx == kGarbageMatrix) {
    if (i == 0) {
      return {-(colour(0) << 4), colour(0) << 4, ir(0)};
    }
    const auto element = static_cast<std::int16_t>(control[i]);
    return {element, element, element};
  }
  const std::uint32_t *m = control + (static_cast<std::size_t>(mx) * 8);
  if (i == 0) {
    return {static_cast<std::int16_t>(m[0]), static_cast<std::int16_t>(m[0] >> 16), static_cast<std::int16_t>(m[1])};
  }
  if (i == 1) {
    return {
        static_cast<std::int16_t>(m[1] >> 16), static_cast<std::int16_t>(m[2]), static_cast<std::int16_t>(m[2] >> 16)};
  }
  return {static_cast<std::int16_t>(m[3]), static_cast<std::int16_t>(m[3] >> 16), static_cast<std::int16_t>(m[4])};
}

// The row's products with vector `v` (V0..V2, or IR for kVectorIr); each fits 32 bits.
std::array<std::int64_t, 3> GteEngine::rowProducts(const std::array<std::int32_t, 3> &row, unsigned v) const {
  if (v == kVectorIr) {
    return {std::int64_t{row[0]} * ir(1), std::int64_t{row[1]} * ir(2), std::int64_t{row[2]} * ir(3)};
  }
  return {
      std::int64_t{row[0]} * vector(v, 0), std::int64_t{row[1]} * vector(v, 1), std::int64_t{row[2]} * vector(v, 2)};
}

void GteEngine::multiplyMatrixByVector(std::uint32_t mx, std::uint32_t v, std::uint32_t cv, std::uint32_t sf, bool lm) {
  const std::uint32_t *control = regs_.REG + 32;
  for (unsigned i = 0; i < 3; ++i) {
    std::int64_t sum = cv == kAddNone ? 0 : shiftedControl(control[(cv * 8) + 5 + i]);
    const std::array<std::int64_t, 3> products = rowProducts(matrixRow(mx, i), v);
    sum = accumulate(i, sum + products[0]);
    // The far colour's first product only sets IR flags, then the sum starts over.
    if (cv == kAddFar) {
      saturateIr(i, static_cast<std::int32_t>(sum >> sf), false);
      sum = 0;
    }
    sum = accumulate(i, sum + products[1]);
    sum = accumulate(i, sum + products[2]);
    setMac(1 + i, sum >> sf);
  }
  macToIr(lm);
}

void GteEngine::projectVertex(unsigned v, const Fields &fields, bool cueDepth) {
  std::uint32_t *data = dr();
  const std::uint32_t *control = regs_.REG + 32;
  std::array<std::int64_t, 3> sum{};
  for (unsigned i = 0; i < 3; ++i) {
    const std::array<std::int64_t, 3> products = rowProducts(matrixRow(kRotationMatrix, i), v);
    std::int64_t s = shiftedControl(control[5 + i]);
    s = accumulate(i, s + products[0]);
    s = accumulate(i, s + products[1]);
    s = accumulate(i, s + products[2]);
    sum[i] = s;
    setMac(1 + i, s >> fields.sf);
  }
  setIr(1, saturateIr(0, mac(1), fields.lm));
  setIr(2, saturateIr(1, mac(2), fields.lm));
  // IR3 saturates MAC3 but flags the depth before the shift.
  const auto depth = static_cast<std::int32_t>(sum[2] >> 12);
  if (depth < -32768 || depth > 32767) {
    flags_ |= 1u << 22;
  }
  const std::int32_t low = fields.lm ? 0 : -32768;
  std::int32_t ir3 = mac(3);
  ir3 = ir3 < low ? low : ir3;
  ir3 = ir3 > 32767 ? 32767 : ir3;
  setIr(3, ir3);
  data[16] = z(1);
  data[17] = z(2);
  data[18] = z(3);
  data[19] = static_cast<std::uint16_t>(saturateZ(depth, false));

  const std::uint16_t h = static_cast<std::uint16_t>(control[kHReg]);
  const std::uint16_t sz3 = z(3);
  const auto hDivSz = static_cast<std::int64_t>(divide(h, sz3, flags_));
  const auto ofx = static_cast<std::int32_t>(control[kOfxReg]);
  const auto ofy = static_cast<std::int32_t>(control[kOfyReg]);
  setMac(0, checkMac0(static_cast<std::int64_t>(ofx) + (ir(1) * hDivSz)) >> 16);
  const auto sx = static_cast<std::int16_t>(saturateScreen(0, mac(0)));
  setMac(0, checkMac0(static_cast<std::int64_t>(ofy) + (ir(2) * hDivSz)) >> 16);
  const auto sy = static_cast<std::int16_t>(saturateScreen(1, mac(0)));
  data[15] = static_cast<std::uint16_t>(sx) | (static_cast<std::uint32_t>(static_cast<std::uint16_t>(sy)) << 16);
  data[12] = data[13];
  data[13] = data[14];
  data[14] = data[15];

  // The place before the SXY word rounds it, at the view depth it was divided by.
  float preciseZ = maxFloat(static_cast<float>(h) / 2.f, static_cast<float>(sz3));
  float preciseHDivSz = static_cast<float>(h) / preciseZ;
  float viewX = static_cast<float>(ir(1));
  float viewY = static_cast<float>(ir(2));
  if (regs_.exactPlaces != 0) {
    const double scale = fields.sf != 0 ? 4096.0 : 1.0;
    const double lowView = fields.lm ? 0.0 : -32768.0;
    const auto exactView = [&](std::int64_t value) {
      const double view = static_cast<double>(value) / scale;
      return view < lowView ? lowView : (view > 32767.0 ? 32767.0 : view);
    };
    double exactZ = static_cast<double>(sum[2]) / 4096.0;
    exactZ = exactZ < 0.0 ? 0.0 : (exactZ > 65535.0 ? 65535.0 : exactZ);
    preciseZ = maxFloat(static_cast<float>(h) / 2.f, static_cast<float>(exactZ));
    preciseHDivSz = static_cast<float>(h) / preciseZ;
    viewX = static_cast<float>(exactView(sum[0]));
    viewY = static_cast<float>(exactView(sum[1]));
  }
  const float offsetX = static_cast<float>(ofx) / static_cast<float>(1 << 16);
  const float offsetY = static_cast<float>(ofy) / static_cast<float>(1 << 16);
  float preciseX = static_cast<float>(static_cast<double>(offsetX) + static_cast<double>(viewX * preciseHDivSz));
  float preciseY = offsetY + (viewY * preciseHDivSz);
  preciseX = maxFloat(-0x400, minFloat(preciseX, 0x3ff));
  preciseY = maxFloat(-0x400, minFloat(preciseY, 0x3ff));
  regs_.places[0] = regs_.places[1];
  regs_.places[1] = regs_.places[2];
  regs_.places[2] = GtePlace{preciseX, preciseY, preciseZ, 0.0f, 0, 0.0f};

  if (cueDepth) {
    const auto dqa = static_cast<std::int16_t>(control[kDqaReg]);
    const auto dqb = static_cast<std::int32_t>(control[kDqbReg]);
    const std::int64_t cue = static_cast<std::int64_t>(dqb) + (dqa * hDivSz);
    setMac(0, checkMac0(cue));
    setIr(0, saturateIr0(static_cast<std::int32_t>(cue >> 12)));
  }
}

void GteEngine::colourMatrixLight(const Fields &fields, unsigned v) {
  multiplyMatrixByVector(kLightMatrix, v, kAddNone, fields.sf, fields.lm);
  multiplyMatrixByVector(kColourMatrix, kVectorIr, kAddBack, fields.sf, fields.lm);
}

void GteEngine::colourColour(const Fields &fields) {
  setMac(1, ((colour(0) << 4) * ir(1)) >> fields.sf);
  setMac(2, ((colour(8) << 4) * ir(2)) >> fields.sf);
  setMac(3, ((colour(16) << 4) * ir(3)) >> fields.sf);
  macToIr(fields.lm);
  macToColourFifo();
}

// DCPL: RGB times IR, cued toward the far colour by IR0.
void GteEngine::depthCueLight(const Fields &fields) {
  const std::array<std::int32_t, 3> irs = {ir(1), ir(2), ir(3)};
  const std::array<std::int32_t, 3> rgb = {colour(0) << 4, colour(8) << 4, colour(16) << 4};
  const std::uint32_t *control = regs_.REG + 32;
  for (unsigned i = 0; i < 3; ++i) {
    setMac(1 + i, truncate44(i, shiftedControl(control[21 + i]) - std::int64_t{rgb[i]} * irs[i]) >> fields.sf);
    setMac(1 + i, truncate44(i, (rgb[i] * irs[i]) + (ir(0) * saturateIr(i, mac(1 + i), false))) >> fields.sf);
  }
  macToIr(fields.lm);
  macToColourFifo();
}

// DPCS on RGBC, or one DPCT step on the oldest colour FIFO entry: the colour cued toward the far colour by IR0.
void GteEngine::depthCue(const Fields &fields, std::uint32_t rgb) {
  const std::uint32_t *control = regs_.REG + 32;
  for (unsigned i = 0; i < 3; ++i) {
    const std::int32_t channel = static_cast<std::int32_t>((rgb >> (8 * i)) & 0xFFu) << 4;
    const auto shifted = static_cast<std::int32_t>(static_cast<std::uint32_t>(channel) << 12);
    setMac(1 + i, truncate44(i, shiftedControl(control[21 + i]) - shifted) >> fields.sf);
    setMac(1 + i,
           truncate44(i, std::int64_t{shifted} + std::int64_t{ir(0)} * saturateIr(i, mac(1 + i), false)) >> fields.sf);
  }
  macToIr(fields.lm);
  macToColourFifo();
}

void GteEngine::interpolate(const Fields &fields) {
  const std::uint32_t *control = regs_.REG + 32;
  for (unsigned i = 0; i < 3; ++i) {
    setMac(1 + i,
           truncate44(
               i,
               shiftedControl(control[21 + i]) -
                   static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::int32_t>(ir(1 + i))) << 12)) >>
               fields.sf);
  }
  // The shift is inside the 44-bit check here, unlike DPCS.
  for (unsigned i = 0; i < 3; ++i) {
    const std::int64_t base =
        static_cast<std::int64_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(ir(1 + i))) << 12);
    setMac(1 + i, truncate44(i, (base + std::int64_t{ir(0)} * saturateIr(i, mac(1 + i), false)) >> fields.sf));
  }
  macToIr(fields.lm);
  macToColourFifo();
}

void GteEngine::normalClip() {
  const std::uint32_t *data = regs_.REG;
  const auto x = [data](unsigned i) {
    return static_cast<std::int32_t>(static_cast<std::int16_t>(data[12 + i]));
  };
  const auto y = [data](unsigned i) {
    return static_cast<std::int32_t>(static_cast<std::int16_t>(data[12 + i] >> 16));
  };
  const std::int64_t sum =
      std::int64_t{x(0)} * (y(1) - y(2)) + std::int64_t{x(1)} * (y(2) - y(0)) + std::int64_t{x(2)} * (y(0) - y(1));
  setMac(0, checkMac0(sum));
}

void GteEngine::averageZ(std::int64_t factor, std::uint64_t sum) {
  const auto average = static_cast<std::int64_t>(static_cast<std::uint64_t>(factor) * sum);
  checkMac0(average);
  setMac(0, average);
  regs_.REG[7] = static_cast<std::uint16_t>(saturateZ(mac(0) >> 12, true));
}

void GteEngine::outerProduct(const Fields &fields) {
  const std::uint32_t *control = regs_.REG + 32;
  const std::int64_t ir1 = ir(1);
  const std::int64_t ir2 = ir(2);
  const std::int64_t ir3 = ir(3);
  const std::int64_t r0 = static_cast<std::int16_t>(control[0]);
  const std::int64_t r1 = static_cast<std::int16_t>(control[2]);
  const std::int64_t r2 = static_cast<std::int16_t>(control[4]);
  setMac(1, static_cast<std::int32_t>(r1 * ir3 - r2 * ir2) >> fields.sf);
  setMac(2, static_cast<std::int32_t>(r2 * ir1 - r0 * ir3) >> fields.sf);
  setMac(3, static_cast<std::int32_t>(r0 * ir2 - r1 * ir1) >> fields.sf);
  macToIr(fields.lm);
}

void GteEngine::square(const Fields &fields) {
  for (unsigned i = 1; i < 4; ++i) {
    const std::int32_t value = ir(i);
    setMac(i, (value * value) >> fields.sf);
  }
  macToIr(fields.lm);
}

void GteEngine::generalPurpose(const Fields &fields, bool accumulateMac) {
  for (unsigned i = 0; i < 3; ++i) {
    const std::int32_t product = ir(0) * ir(1 + i);
    if (accumulateMac) {
      const auto previous =
          static_cast<std::int64_t>(static_cast<std::uint64_t>(static_cast<std::int64_t>(mac(1 + i))) << fields.sf);
      setMac(1 + i, truncate44(i, previous + product) >> fields.sf);
    } else {
      setMac(1 + i, product >> fields.sf);
    }
  }
  macToIr(fields.lm);
  macToColourFifo();
}

void GteEngine::execute(std::uint32_t instruction) {
  flags_ = 0;
  const Fields fields{.sf = (instruction & (1u << 19)) != 0 ? 12u : 0u,
                      .mx = (instruction >> 17) & 3u,
                      .v = (instruction >> 15) & 3u,
                      .cv = (instruction >> 13) & 3u,
                      .lm = ((instruction >> 10) & 1u) != 0};
  switch (instruction & 0x3F) {
  case 0x00:
  case 0x01:
    projectVertex(0, fields, true);
    break;
  case 0x06:
    normalClip();
    break;
  case 0x0C:
    outerProduct(fields);
    break;
  case 0x10:
    depthCue(fields, regs_.REG[6]);
    break;
  case 0x11:
    interpolate(fields);
    break;
  case 0x12:
    multiplyMatrixByVector(fields.mx, fields.v, fields.cv, fields.sf, fields.lm);
    break;
  case 0x13:
    colourMatrixLight(fields, 0);
    depthCueLight(fields);
    break;
  case 0x14:
    multiplyMatrixByVector(kColourMatrix, kVectorIr, kAddBack, fields.sf, fields.lm);
    depthCueLight(fields);
    break;
  case 0x16:
    for (unsigned v = 0; v < 3; ++v) {
      colourMatrixLight(fields, v);
      depthCueLight(fields);
    }
    break;
  case 0x1B:
    colourMatrixLight(fields, 0);
    colourColour(fields);
    break;
  case 0x1C:
    multiplyMatrixByVector(kColourMatrix, kVectorIr, kAddBack, fields.sf, fields.lm);
    colourColour(fields);
    break;
  case 0x1E:
    colourMatrixLight(fields, 0);
    macToColourFifo();
    break;
  case 0x20:
    for (unsigned v = 0; v < 3; ++v) {
      colourMatrixLight(fields, v);
      macToColourFifo();
    }
    break;
  case 0x28:
    square(fields);
    break;
  case 0x1A:
  case 0x29:
    depthCueLight(fields);
    break;
  case 0x2A:
    for (unsigned step = 0; step < 3; ++step) {
      depthCue(fields, regs_.REG[20]);
    }
    break;
  case 0x2D:
    averageZ(static_cast<std::int16_t>(regs_.REG[32 + kZsf3Reg]), std::uint64_t{z(1)} + z(2) + z(3));
    break;
  case 0x2E:
    averageZ(static_cast<std::int16_t>(regs_.REG[32 + kZsf4Reg]), std::uint64_t{z(0)} + z(1) + z(2) + z(3));
    break;
  case 0x30:
    projectVertex(0, fields, false);
    projectVertex(1, fields, false);
    projectVertex(2, fields, true);
    break;
  case 0x3D:
    generalPurpose(fields, false);
    break;
  case 0x3E:
    generalPurpose(fields, true);
    break;
  case 0x3F:
    for (unsigned v = 0; v < 3; ++v) {
      colourMatrixLight(fields, v);
      colourColour(fields);
    }
    break;
  default:
    break;
  }
  if ((flags_ & kFlagErrorBits) != 0) {
    flags_ |= 1u << 31;
  }
  regs_.FLAGS = flags_;
  cr()[kFlagReg] = flags_;
}

} // namespace psx::cpu
