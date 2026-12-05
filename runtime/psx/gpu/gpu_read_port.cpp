// gpu_read_port.cpp — GPUREAD (psx-spx "VRAM to CPU blitting", "GP1(10h) Get GPU Info").
#include "gpu_read_port.h"

#include <array>
#include <span>

namespace psx::gpu {
namespace {

// GP1(10) indices of a v2 GPU; 10h and up mirror 00h-0Fh, and the others leave GPUREAD as it was.
constexpr std::uint32_t kInfoTextureWindow = 0x2;
constexpr std::uint32_t kInfoAreaTopLeft = 0x3;
constexpr std::uint32_t kInfoAreaBottomRight = 0x4;
constexpr std::uint32_t kInfoOffset = 0x5;
constexpr std::uint32_t kInfoVersion = 0x7;
constexpr std::uint32_t kInfoZero = 0x8;
constexpr std::uint32_t kGpuVersion = 2;

// E2-E4 answer 20 bits, E5 22.
constexpr std::uint32_t kAreaBits = 0xFFFFFu;
constexpr std::uint32_t kOffsetBits = 0x3FFFFFu;

} // namespace

void GpuReadPort::begin(Gp0RectWords words, VramReader &vram) {
  const Gp0VramRect rect = Gp0Command::transferRegion(words);
  const std::size_t count = static_cast<std::size_t>(rect.width) * static_cast<std::size_t>(rect.height);
  // Words carry two pixels; an odd count sends one more halfword.
  pixels_.assign(count + (count & 1u), 0);
  vram.read({rect.x, rect.y, rect.width, rect.height}, std::span(pixels_.data(), count));
  next_ = 0;
}

std::uint32_t GpuReadPort::read() {
  if (reading()) {
    latch_ = pixels_[next_] | (static_cast<std::uint32_t>(pixels_[next_ + 1]) << 16);
    next_ += 2;
    if (!reading()) {
      pixels_.clear();
      next_ = 0;
    }
  }
  return latch_;
}

void GpuReadPort::info(std::uint32_t operand, const Gp0DrawRegisters &draw) {
  const std::array<std::uint32_t, 6> words = environmentWords(draw);
  switch (operand & 0xFu) {
  case kInfoTextureWindow:
    latch_ = words[1] & kAreaBits;
    break;
  case kInfoAreaTopLeft:
    latch_ = words[2] & kAreaBits;
    break;
  case kInfoAreaBottomRight:
    latch_ = words[3] & kAreaBits;
    break;
  case kInfoOffset:
    latch_ = words[4] & kOffsetBits;
    break;
  case kInfoVersion:
    latch_ = kGpuVersion;
    break;
  case kInfoZero:
    latch_ = 0;
    break;
  default:
    break;
  }
}

void GpuReadPort::cancel() {
  pixels_.clear();
  next_ = 0;
}

void GpuReadPort::save(psx::platform::BlobWriter &out) const {
  out.u32(latch_);
}

void GpuReadPort::load(psx::platform::BlobReader &in) {
  latch_ = in.u32();
  cancel();
}

} // namespace psx::gpu
