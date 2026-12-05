// device_vram.h — class DeviceVram: the GPU device's VRAM, settled when read.
#pragma once

#include "vram_rect.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace psx::gpu {

// Where VRAM is answered from: a reader settles what it is about to read before it reads it.
class VramReader {
public:
  // VRAM with `rect` (wrapping at VRAM's edges) settled; pixels outside it may lag.
  virtual std::span<const std::uint16_t> settled(VramRect rect) = 0;
  // `rect` (wrapping at VRAM's edges) copied row-major into `out`, which holds width * height words.
  virtual void read(VramRect rect, std::span<std::uint16_t> out) = 0;

protected:
  VramReader() = default;
  ~VramReader() = default;
  VramReader(const VramReader &) = default;
  VramReader &operator=(const VramReader &) = default;
  VramReader(VramReader &&) = default;
  VramReader &operator=(VramReader &&) = default;
};

// A handle on the device's VRAM. Holding one costs nothing: a present that never reads VRAM settles nothing.
class DeviceVram {
public:
  DeviceVram() = default;
  explicit DeviceVram(VramReader &reader) : reader_(&reader) {}

  // All of VRAM, 1024x512.
  [[nodiscard]] std::span<const std::uint16_t> all() const {
    return settled({0, 0, kVramWidth, kVramHeight});
  }
  // VRAM with `rect` (wrapping at VRAM's edges) settled; pixels outside it may lag.
  [[nodiscard]] std::span<const std::uint16_t> settled(VramRect rect) const {
    return reader_->settled(rect);
  }
  // `rect` (wrapping at VRAM's edges) copied row-major into `out`, which holds width * height words.
  void read(VramRect rect, std::span<std::uint16_t> out) const {
    reader_->read(rect, out);
  }

private:
  VramReader *reader_ = nullptr;
};

} // namespace psx::gpu
