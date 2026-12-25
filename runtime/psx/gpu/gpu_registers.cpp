// gpu_registers.cpp — GP1 commands and GPUSTAT, written from psx-spx "GPU Display Control Commands (GP1)" and
// "GPU Status Register".
#include "gpu_registers.h"

#include <lucent/log.h>

namespace psx::gpu {
namespace {

constexpr std::uint32_t kGp1AckInterrupt = 0x02;
constexpr std::uint32_t kGp1DisplayEnable = 0x03;
constexpr std::uint32_t kGp1DmaDirection = 0x04;
constexpr std::uint32_t kGp1DisplayStart = 0x05;
constexpr std::uint32_t kGp1HorizontalRange = 0x06;
constexpr std::uint32_t kGp1VerticalRange = 0x07;
constexpr std::uint32_t kGp1DisplayMode = 0x08;
constexpr std::uint32_t kGp1InfoLast = 0x1F;

// GPUSTAT bit 25 per GP1(04) direction.
constexpr std::uint32_t kDmaFifo = 1;
constexpr std::uint32_t kDmaToGpu = 2;
constexpr std::uint32_t kDmaFromGpu = 3;

constexpr std::uint32_t bit(bool on, unsigned at) {
  return on ? 1u << at : 0u;
}

constexpr std::uint32_t modeBit(std::uint32_t mode, unsigned from, unsigned at) {
  return ((mode >> from) & 1u) << at;
}

} // namespace

std::uint32_t GpuRegisters::gp1(std::uint32_t word) {
  std::uint32_t command = (word >> 24) & 0x3Fu;
  const std::uint32_t operand = word & 0xFFFFFFu;
  if (command > kGp1Info && command <= kGp1InfoLast) {
    command = kGp1Info;
  }
  switch (command) {
  case kGp1Reset:
    // As GP1(01) to GP1(08) with their defaults; GP1(09) keeps its value.
    display_ = DisplayRegisters{};
    dmaDirection_ = 0;
    interruptPending_ = false;
    break;
  case kGp1AckInterrupt:
    interruptPending_ = false;
    break;
  case kGp1DisplayEnable: {
    const bool off = (operand & 1u) != 0;
    if (off != display_.off) {
      lucent::debug("gp1", "GP1(03) display {}", off ? "off" : "on");
    }
    display_.off = off;
    break;
  }
  case kGp1DmaDirection:
    dmaDirection_ = operand & 3u;
    break;
  case kGp1DisplayStart:
    display_.xStart = operand & 0x3FFu;
    display_.yStart = (operand >> 10) & 0x1FFu;
    break;
  case kGp1HorizontalRange:
    display_.horizStart = operand & 0xFFFu;
    display_.horizEnd = (operand >> 12) & 0xFFFu;
    break;
  case kGp1VerticalRange: {
    const std::uint32_t start = operand & 0x3FFu;
    const std::uint32_t end = (operand >> 10) & 0x3FFu;
    if (start != display_.vertStart || end != display_.vertEnd) {
      lucent::debug("gp1", "GP1(07) scanlines {}..{}", start, end);
    }
    display_.vertStart = start;
    display_.vertEnd = end;
    break;
  }
  case kGp1DisplayMode:
    display_.mode = operand & 0xFFu;
    break;
  case kGp1TextureDisable:
    texDisableAllowed_ = (operand & 1u) != 0;
    break;
  default:
    break;
  }
  return command;
}

std::uint32_t GpuRegisters::status(const Gp0DrawRegisters &draw, Gp0FifoState fifo, bool reading) const {
  const std::uint32_t mode = display_.mode;
  std::uint32_t value = draw.texPage; // bits 0-8: E1 bits 0-8
  value |= bit(draw.dither, 9);
  value |= bit(draw.drawToDisplay, 10);
  value |= bit(draw.state.maskSet, 11);
  value |= bit(draw.state.maskCheck, 12);
  value |= bit(!clock_.oddField(), 13);
  value |= modeBit(mode, 7, 14);
  value |= bit(draw.texDisable, 15);
  value |= modeBit(mode, 6, 16);
  value |= (mode & 3u) << 17;
  value |= ((mode >> 2) & 0xFu) << 19; // GP1(08) bits 2-5 at 19-22
  value |= bit(display_.off, 23);
  value |= bit(interruptPending_, 24);
  const bool commandReady = fifo.idle && !reading;
  // Words are taken as they are written, so the FIFO is never full.
  const bool request = dmaDirection_ == kDmaFifo      ? true
                       : dmaDirection_ == kDmaToGpu   ? fifo.readyForCommand
                       : dmaDirection_ == kDmaFromGpu ? reading
                                                      : false;
  value |= bit(request, 25);
  value |= bit(commandReady, 26);
  value |= bit(reading, 27);
  value |= bit(fifo.readyForCommand, 28);
  value |= dmaDirection_ << 29;
  value |= bit(clock_.oddReadoutRow(display_), 31);
  return value;
}

void GpuRegisters::save(psx::platform::BlobWriter &out) const {
  display_.save(out);
  clock_.save(out);
  out.u32(dmaDirection_);
  out.boolean(interruptPending_);
  out.boolean(texDisableAllowed_);
}

bool GpuRegisters::load(psx::platform::BlobReader &in) {
  display_.load(in);
  if (!clock_.load(in)) {
    return false;
  }
  dmaDirection_ = in.u32();
  interruptPending_ = in.boolean();
  texDisableAllowed_ = in.boolean();
  return in.ok() && dmaDirection_ < 4u && display_.mode <= 0xFFu;
}

} // namespace psx::gpu
