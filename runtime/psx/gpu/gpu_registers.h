// gpu_registers.h — the GPU's GP1 register file and GPUSTAT. Written from psx-spx "GPU Display Control Commands
// (GP1)" and "GPU Status Register".
#pragma once

#include "blob_codec.h"
#include "display_registers.h"
#include "gp0_draw_state.h"
#include "scanline_clock.h"

#include <cstdint>

namespace psx::gpu {

// GPUSTAT's command-FIFO bits, from where the GP0 stream stands (Gp0RecordTap::fifo).
struct Gp0FifoState {
  bool idle = true;            // bit 26: no command in progress and nothing queued
  bool readyForCommand = true; // bit 28
};

// GP1 commands the device composes with other owners.
inline constexpr std::uint32_t kGp1Reset = 0x00;
inline constexpr std::uint32_t kGp1ResetCommandBuffer = 0x01;
inline constexpr std::uint32_t kGp1TextureDisable = 0x09;
inline constexpr std::uint32_t kGp1Info = 0x10;

class GpuRegisters {
public:
  // GP1 `word` into the registers it sets; its command, GP1(40-FF) folded onto 00-3F and 11-1F onto 10.
  std::uint32_t gp1(std::uint32_t word);
  // GP0(1F): GPUSTAT bit 24 until GP1(02) or GP1(00).
  void requestInterrupt() {
    interruptPending_ = true;
  }
  // The scanline clock runs to CPU tick `cpuTicks`.
  void advanceTo(std::uint64_t cpuTicks) {
    clock_.advanceTo(cpuTicks, display_);
  }
  // GPUSTAT read now.
  [[nodiscard]] std::uint32_t status(const Gp0DrawRegisters &draw, Gp0FifoState fifo, bool reading) const;

  [[nodiscard]] const DisplayRegisters &display() const {
    return display_;
  }
  // GP1(09) bit 0: E1 bit 11 takes effect.
  [[nodiscard]] bool texDisableAllowed() const {
    return texDisableAllowed_;
  }
  // The row parity an interlaced display leaves undrawn now, -1 when it draws both.
  [[nodiscard]] int skipParity() const {
    return clock_.skipParity(display_);
  }

  void save(psx::platform::BlobWriter &out) const;
  // False when the registers read do not decode.
  bool load(psx::platform::BlobReader &in);

private:
  DisplayRegisters display_;
  ScanlineClock clock_;
  std::uint32_t dmaDirection_ = 0; // GP1(04), 2 bits
  bool interruptPending_ = false;
  bool texDisableAllowed_ = false;
};

} // namespace psx::gpu
