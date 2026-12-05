// scanline_clock.cpp — scanlines and fields of the video clock (psx-spx "GPU Timings").
#include "scanline_clock.h"

namespace psx::gpu {

void ScanlineClock::advanceTo(std::uint64_t cpuTicks, const DisplayRegisters &display) {
  if (!started_ || cpuTicks < ticks_) {
    started_ = true;
    ticks_ = cpuTicks;
    return;
  }
  // Whole seconds apart, so the product cannot overflow over any gap.
  const std::uint64_t elapsed = cpuTicks - ticks_;
  ticks_ = cpuTicks;
  const std::uint64_t owed = remainder_ + ((elapsed % kCpuClockHz) * kVideoClockHz);
  std::uint64_t clocks = ((elapsed / kCpuClockHz) * kVideoClockHz) + (owed / kCpuClockHz);
  remainder_ = owed % kCpuClockHz;
  const std::uint64_t lineLength = display.pal() ? kPalLineClocks : kNtscLineClocks;
  while (lineClocks_ + clocks >= lineLength) {
    clocks -= lineLength - lineClocks_;
    lineClocks_ = 0;
    endLine(display);
  }
  lineClocks_ += clocks;
}

std::uint32_t ScanlineClock::fieldLines(const DisplayRegisters &display) const {
  const std::uint32_t lines = display.pal() ? kPalLines : kNtscLines;
  return display.interlaced() && oddField_ ? lines - 1u : lines;
}

void ScanlineClock::endLine(const DisplayRegisters &display) {
  ++line_;
  if (line_ == display.vertEnd) {
    oddField_ = display.interlaced() && !oddField_;
  }
  if (line_ >= fieldLines(display)) {
    line_ = 0;
  }
}

bool ScanlineClock::oddReadoutRow(const DisplayRegisters &display) const {
  if (line_ < display.vertStart || line_ >= display.vertEnd) {
    return false;
  }
  if (display.interlaced480()) {
    return skipParity(display) != 0;
  }
  return ((display.yStart + (line_ - display.vertStart)) & 1u) != 0;
}

int ScanlineClock::skipParity(const DisplayRegisters &display) const {
  if (!display.interlaced480()) {
    return -1;
  }
  return static_cast<int>((display.yStart + (oddField_ ? 1u : 0u)) & 1u);
}

void ScanlineClock::save(psx::platform::BlobWriter &out) const {
  out.boolean(started_);
  out.u64(ticks_);
  out.u64(remainder_);
  out.u64(lineClocks_);
  out.u32(line_);
  out.boolean(oddField_);
}

bool ScanlineClock::load(psx::platform::BlobReader &in) {
  started_ = in.boolean();
  ticks_ = in.u64();
  remainder_ = in.u64();
  lineClocks_ = in.u64();
  line_ = in.u32();
  oddField_ = in.boolean();
  return in.ok() && remainder_ < kCpuClockHz && lineClocks_ < kNtscLineClocks && line_ < kPalLines;
}

} // namespace psx::gpu
