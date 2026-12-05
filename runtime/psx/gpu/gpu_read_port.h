// gpu_read_port.h — GPUREAD: a GP0(C0) VRAM read's words and GP1(10)'s answers. Written from psx-spx "VRAM to CPU
// blitting" and "GP1(10h) Get GPU Info".
#pragma once

#include "blob_codec.h"
#include "device_vram.h"
#include "gp0_command.h"
#include "gp0_draw_state.h"

#include <cstdint>
#include <vector>

namespace psx::gpu {

class GpuReadPort {
public:
  // GP0(C0)'s rect words: its pixels are taken from `vram` now.
  void begin(Gp0RectWords words, VramReader &vram);
  // GPUSTAT bit 27: a VRAM read still has words to send.
  [[nodiscard]] bool reading() const {
    return next_ < pixels_.size();
  }
  // One GPUREAD word: the read's next two pixels, or the value GPUREAD last latched.
  std::uint32_t read();
  // GP1(10) under the draw environment `draw`.
  void info(std::uint32_t operand, const Gp0DrawRegisters &draw);
  // GP1(01) and GP1(00): the read in progress ends.
  void cancel();

  // Between reads only.
  void save(psx::platform::BlobWriter &out) const;
  void load(psx::platform::BlobReader &in);

private:
  std::uint32_t latch_ = 0; // GPUREAD outside a read: the last word sent or GP1(10) answer
  std::vector<std::uint16_t> pixels_;
  std::size_t next_ = 0;
};

} // namespace psx::gpu
