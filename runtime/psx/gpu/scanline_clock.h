// scanline_clock.h — the video clock's scanline and field: what GPUSTAT bits 13 and 31 and the interlaced draw skip
// read. Written from psx-spx "GPU Timings" and "GPU Status Register".
#pragma once

#include "blob_codec.h"
#include "display_registers.h"
#include "emulated_time.h"

#include <cstdint>

namespace psx::gpu {

// psx-spx: an NTSC console's video clock is 53.693175 MHz whatever GP1(08) selects; a scanline is 3413 video clocks
// (3406 in PAL mode) and a frame 263 scanlines (314 PAL), 262.5 (312.5) interlaced, here fields of 263 and 262.
class ScanlineClock {
public:
  // The clock runs to CPU tick `cpuTicks` under `display`; the first call, or a tick behind the clock, starts it there.
  void advanceTo(std::uint64_t cpuTicks, const DisplayRegisters &display);

  // GPUSTAT bit 31: 0 outside the GP1(07) display range (vblank); inside it the parity of the VRAM row the display
  // reads, which changes per scanline at 240 lines and per field at 480.
  [[nodiscard]] bool oddReadoutRow(const DisplayRegisters &display) const;
  // The interlaced field shown since the last vblank began is the odd one; GPUSTAT bit 13 is its negation, so 1
  // without interlace.
  [[nodiscard]] bool oddField() const {
    return oddField_;
  }
  // The VRAM row parity a 480-line display reads this field, which drawing with E1 bit 10 clear leaves alone; -1 at
  // 240 lines.
  [[nodiscard]] int skipParity(const DisplayRegisters &display) const;

  void save(psx::platform::BlobWriter &out) const;
  // False when the clock read does not decode.
  bool load(psx::platform::BlobReader &in);

private:
  static constexpr std::uint64_t kVideoClockHz = 53'693'175;
  static constexpr std::uint64_t kCpuClockHz = psx::frame::kNominalPsxCpuHz;
  static constexpr std::uint64_t kNtscLineClocks = 3413;
  static constexpr std::uint64_t kPalLineClocks = 3406;
  static constexpr std::uint32_t kNtscLines = 263;
  static constexpr std::uint32_t kPalLines = 314;

  [[nodiscard]] std::uint32_t fieldLines(const DisplayRegisters &display) const;
  void endLine(const DisplayRegisters &display);

  bool started_ = false;
  std::uint64_t ticks_ = 0;
  std::uint64_t remainder_ = 0;  // video clocks owed, in 1/kCpuClockHz
  std::uint64_t lineClocks_ = 0; // video clocks run in the current scanline
  std::uint32_t line_ = 0;       // the scanline of the field
  bool oddField_ = false;
};

} // namespace psx::gpu
