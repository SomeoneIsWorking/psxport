#include "gte_engine.h"

#include "unr_table.h"

#include <array>
#include <bit>

namespace psx::cpu {

namespace {

enum Matrix : std::uint8_t { kRotationMatrix, kLightMatrix, kColourMatrix, kGarbageMatrix };
enum AddVector : std::uint8_t { kAddTranslation, kAddBack, kAddFar, kAddNone };
inline constexpr unsigned kVectorIr = 3;
inline constexpr std::array<std::uint32_t, 3> kMatrixBase = {gte::kRotation, gte::kLight0, gte::kLightColour};
inline constexpr std::array<std::uint32_t, 3> kAddBase = {gte::kTranslationX, gte::kBackRed, gte::kFarRed};
inline constexpr std::uint32_t kFlagErrorBits = 0x7F87E000u;
inline constexpr std::uint32_t kFlagMac0Negative = 1u << 15;
inline constexpr std::uint32_t kFlagMac0Positive = 1u << 16;
inline constexpr std::uint32_t kFlagDivide = 1u << 17;
inline constexpr std::uint32_t kFlagSz = 1u << 18;
inline constexpr std::uint32_t kFlagIr0 = 1u << 12;

// The 16-bit control registers: they read back sign-extended, and CTC2 keeps the upper half they drop.
constexpr bool isHalfControl(std::uint32_t reg) {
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

std::uint32_t signExtend16(std::uint32_t word) {
  return static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(word)));
}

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

// A NaN place (H and SZ3 both 0) clamps to the upper bound.
float minFloat(float a, float b) {
  return a < b ? a : b;
}
float maxFloat(float a, float b) {
  return a > b ? a : b;
}

// H / SZ3 as psx-spx gives the divider: a UNR seed, two Newton-Raphson steps, 17 bits saturated.
std::uint32_t divide(std::uint32_t h, std::uint32_t sz3, std::uint32_t &flags) {
  if (h >= sz3 * 2) {
    flags |= kFlagDivide;
    return 0x1FFFF;
  }
  const auto z = static_cast<unsigned>(std::countl_zero(static_cast<std::uint16_t>(sz3)));
  const std::uint64_t n = std::uint64_t{h} << z;
  std::int64_t d = std::int64_t{sz3} << z;
  const std::int64_t u = gte::kUnrTable[(d - 0x7FC0) >> 7] + 0x101;
  d = (0x2000080 - (d * u)) >> 8;
  d = (0x80 + (d * u)) >> 8;
  const std::uint64_t quotient = ((n * static_cast<std::uint64_t>(d)) + 0x8000) >> 16;
  return quotient > 0x1FFFFu ? 0x1FFFFu : static_cast<std::uint32_t>(quotient);
}

} // namespace

std::int16_t GteEngine::vector(unsigned v, unsigned element) const {
  const std::uint32_t word = regs_.REG[(v * 2) + (element == 2 ? 1 : 0)];
  return static_cast<std::int16_t>(word >> (element == 1 ? 16 : 0));
}

std::uint32_t GteEngine::readData(std::uint32_t reg) const {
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

void GteEngine::writeData(std::uint32_t reg, std::uint32_t value) {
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

std::uint32_t GteEngine::readControl(std::uint32_t reg) const {
  const std::uint32_t value = regs_.REG[32 + (reg & 0x1F)];
  return isHalfControl(reg & 0x1F) ? signExtend16(value) : value;
}

void GteEngine::writeControl(std::uint32_t reg, std::uint32_t value) {
  const unsigned which = reg & 0x1F;
  const std::uint32_t mask = isHalfControl(which) ? 0xFFFFu : 0xFFFFFFFFu;
  std::uint32_t *control = cr();
  value &= mask;
  control[which] = value | (control[which] & ~mask);
  if (which == gte::kFlag) {
    control[gte::kFlag] = (value & 0x7FFFF000u) | ((value & kFlagErrorBits) != 0 ? (1u << 31) : 0u);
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
  data[gte::kRgb0] = data[gte::kRgb1];
  data[gte::kRgb1] = data[gte::kRgb2];
  data[gte::kRgb2] = saturateColour(0, mac(1) >> 4) |
                     (static_cast<std::uint32_t>(saturateColour(1, mac(2) >> 4)) << 8) |
                     (static_cast<std::uint32_t>(saturateColour(2, mac(3) >> 4)) << 16) |
                     (static_cast<std::uint32_t>(colour(24)) << 24);
}

// SXYP's word enters the screen FIFO, pushing SXY0 out.
void GteEngine::pushScreenFifo() {
  std::uint32_t *data = dr();
  data[gte::kSxy0] = data[gte::kSxy1];
  data[gte::kSxy1] = data[gte::kSxy2];
  data[gte::kSxy2] = data[gte::kSxyP];
}

// Row `i` of matrix `mx`; the fourth selector reads a garbage matrix of RGB, IR0 and two rotation elements.
std::array<std::int32_t, 3> GteEngine::matrixRow(std::uint32_t mx, unsigned i) const {
  const std::uint32_t *control = regs_.REG + 32;
  if (mx == kGarbageMatrix) {
    if (i == 0) {
      return {-(colour(0) << 4), colour(0) << 4, ir(0)};
    }
    const auto element = static_cast<std::int16_t>(control[gte::kRotation + i]);
    return {element, element, element};
  }
  const std::uint32_t *m = control + kMatrixBase[mx];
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
    std::int64_t sum = cv == kAddNone ? 0 : shiftedControl(control[kAddBase[cv] + i]);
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
    std::int64_t s = shiftedControl(control[gte::kTranslationX + i]);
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
  data[gte::kSz0] = z(1);
  data[gte::kSz1] = z(2);
  data[gte::kSz2] = z(3);
  data[gte::kSz3] = static_cast<std::uint16_t>(saturateZ(depth, false));

  const std::uint16_t h = static_cast<std::uint16_t>(control[gte::kH]);
  const std::uint16_t sz3 = z(3);
  const auto hDivSz = static_cast<std::int64_t>(divide(h, sz3, flags_));
  const auto ofx = static_cast<std::int32_t>(control[gte::kOfx]);
  const auto ofy = static_cast<std::int32_t>(control[gte::kOfy]);
  setMac(0, checkMac0(static_cast<std::int64_t>(ofx) + (ir(1) * hDivSz)) >> 16);
  const auto sx = static_cast<std::int16_t>(saturateScreen(0, mac(0)));
  setMac(0, checkMac0(static_cast<std::int64_t>(ofy) + (ir(2) * hDivSz)) >> 16);
  const auto sy = static_cast<std::int16_t>(saturateScreen(1, mac(0)));
  data[gte::kSxyP] =
      static_cast<std::uint16_t>(sx) | (static_cast<std::uint32_t>(static_cast<std::uint16_t>(sy)) << 16);
  pushScreenFifo();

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
  float preciseX = offsetX + (viewX * preciseHDivSz);
  float preciseY = offsetY + (viewY * preciseHDivSz);
  preciseX = maxFloat(-0x400, minFloat(preciseX, 0x3ff));
  preciseY = maxFloat(-0x400, minFloat(preciseY, 0x3ff));
  regs_.places[0] = regs_.places[1];
  regs_.places[1] = regs_.places[2];
  regs_.places[2] = GtePlace{preciseX, preciseY, preciseZ, 0.0f, 0, 0.0f, 0};

  if (cueDepth) {
    const auto dqa = static_cast<std::int16_t>(control[gte::kDqa]);
    const auto dqb = static_cast<std::int32_t>(control[gte::kDqb]);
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

// MAC = start cued toward the far colour by IR0; the first step's IR only sets flags.
void GteEngine::cueTowardFar(const Fields &fields, const std::array<std::int64_t, 3> &start) {
  const std::uint32_t *control = regs_.REG + 32;
  for (unsigned i = 0; i < 3; ++i) {
    setMac(1 + i, accumulate(i, shiftedControl(control[gte::kFarRed + i]) - start[i]) >> fields.sf);
    setMac(1 + i, accumulate(i, start[i] + (std::int64_t{ir(0)} * saturateIr(i, mac(1 + i), false))) >> fields.sf);
  }
  macToIr(fields.lm);
  macToColourFifo();
}

// DCPL: RGB times IR, cued toward the far colour.
void GteEngine::depthCueLight(const Fields &fields) {
  std::array<std::int64_t, 3> start{};
  for (unsigned i = 0; i < 3; ++i) {
    start[i] = std::int64_t{colour(8 * i)} * 16 * ir(1 + i);
  }
  cueTowardFar(fields, start);
}

// DPCS on RGBC, or one DPCT step on the oldest colour FIFO entry.
void GteEngine::depthCue(const Fields &fields, std::uint32_t rgb) {
  std::array<std::int64_t, 3> start{};
  for (unsigned i = 0; i < 3; ++i) {
    start[i] = std::int64_t{(rgb >> (8 * i)) & 0xFFu} << 16;
  }
  cueTowardFar(fields, start);
}

void GteEngine::normalClip() {
  const std::uint32_t *data = regs_.REG;
  const auto x = [data](unsigned i) {
    return static_cast<std::int32_t>(static_cast<std::int16_t>(data[gte::kSxy0 + i]));
  };
  const auto y = [data](unsigned i) {
    return static_cast<std::int32_t>(static_cast<std::int16_t>(data[gte::kSxy0 + i] >> 16));
  };
  const std::int64_t sum =
      std::int64_t{x(0)} * (y(1) - y(2)) + std::int64_t{x(1)} * (y(2) - y(0)) + std::int64_t{x(2)} * (y(0) - y(1));
  setMac(0, checkMac0(sum));
}

void GteEngine::averageZ(std::int64_t factor, std::uint64_t sum) {
  const auto average = static_cast<std::int64_t>(static_cast<std::uint64_t>(factor) * sum);
  checkMac0(average);
  setMac(0, average);
  regs_.REG[gte::kOtz] = static_cast<std::uint16_t>(saturateZ(mac(0) >> 12, true));
}

void GteEngine::outerProduct(const Fields &fields) {
  const std::uint32_t *control = regs_.REG + 32;
  const std::int64_t ir1 = ir(1);
  const std::int64_t ir2 = ir(2);
  const std::int64_t ir3 = ir(3);
  const std::int64_t r0 = static_cast<std::int16_t>(control[gte::kRotation]);
  const std::int64_t r1 = static_cast<std::int16_t>(control[gte::kRotation + 2]);
  const std::int64_t r2 = static_cast<std::int16_t>(control[gte::kRotation + 4]);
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
      setMac(1 + i, accumulate(i, previous + product) >> fields.sf);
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
    depthCue(fields, regs_.REG[gte::kRgbc]);
    break;
  case 0x11:
    cueTowardFar(fields, {std::int64_t{ir(1)} << 12, std::int64_t{ir(2)} << 12, std::int64_t{ir(3)} << 12});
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
      depthCue(fields, regs_.REG[gte::kRgb0]);
    }
    break;
  case 0x2D:
    averageZ(static_cast<std::int16_t>(regs_.REG[32 + gte::kZsf3]), std::uint64_t{z(1)} + z(2) + z(3));
    break;
  case 0x2E:
    averageZ(static_cast<std::int16_t>(regs_.REG[32 + gte::kZsf4]), std::uint64_t{z(0)} + z(1) + z(2) + z(3));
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
  cr()[gte::kFlag] = flags_;
}

} // namespace psx::cpu
