// vram_mirror.h — the VRAM pixels the CPU side writes (uploads, fills, VRAM copies) as gpu.c writes them, and which
// pixels a draw may have written since.
#pragma once

#include "frame_record.h"
#include "record_geometry.h"
#include "vram_bitmap.h"
#include "vram_rect.h"

#include <cstdint>
#include <span>
#include <vector>

namespace psx::gpu {

// A pixel is known while no draw may have written it since an upload, fill or copy of known pixels did; a drawn pixel
// holds whatever the mirror last knew and is answered elsewhere.
class VramMirror {
public:
  VramMirror();

  // gpu.c FBWriteWord over `upload`'s rect: a pixel whose mask bit is set stays when the upload checks it.
  void upload(const present::VramUpload &upload, std::span<const std::uint16_t> pixels);
  // An upload cut short: its rect holds some of its pixels.
  void interrupted(const present::VramUpload &upload);
  // gpu.c Command_FBFill: no mask test; rows of the skipped parity stay.
  void fill(const present::VramFill &fill);
  // gpu.c Command_FBCopy, 128 pixels a chunk; a drawn source pixel lands drawn.
  void copy(const present::VramCopy &copy);
  // A draw may have written `rect`, clipped to its draw area.
  void drew(RecordRect rect);
  // Every pixel from `all` (1024x512), none drawn: a machine state's VRAM.
  void seed(std::span<const std::uint16_t> all);

  [[nodiscard]] bool anyDrawn(VramRect rect) const;
  // `rect` (wrapping at VRAM's edges) row-major into `out`.
  void read(VramRect rect, std::span<std::uint16_t> out) const;

private:
  // gpu.c wraps every VRAM address at the edges.
  [[nodiscard]] static int wrapX(int x) {
    return static_cast<int>(static_cast<unsigned>(x) & (kVramWidth - 1u));
  }
  [[nodiscard]] static int wrapY(int y) {
    return static_cast<int>(static_cast<unsigned>(y) & (kVramHeight - 1u));
  }
  [[nodiscard]] std::uint16_t pixelAt(int x, int y) const {
    return pixels_[(static_cast<std::size_t>(wrapY(y)) * kVramWidth) + static_cast<std::size_t>(wrapX(x))];
  }
  [[nodiscard]] std::uint16_t &at(int x, int y) {
    return pixels_[(static_cast<std::size_t>(wrapY(y)) * kVramWidth) + static_cast<std::size_t>(wrapX(x))];
  }
  [[nodiscard]] bool drawnAt(int x, int y) const {
    return drawn_.test({wrapX(x), wrapY(y)});
  }
  void setDrawn(int x, int y, bool on) {
    drawn_.set({wrapX(x), wrapY(y)}, on);
  }
  // `rect`'s pixels (wrapping) drawn or not.
  void markRect(VramRect rect, bool on);

  std::vector<std::uint16_t> pixels_;
  VramBitmap drawn_;
};

} // namespace psx::gpu
