// vram_mirror.h — the VRAM pixels the CPU side writes (uploads, fills, VRAM copies) as the device writes them, and
// which pixels a draw may have written since.
#pragma once

#include "device_vram.h"
#include "frame_record.h"
#include "record_geometry.h"
#include "vram_bitmap.h"
#include "vram_rect.h"

#include <cstdint>
#include <span>
#include <vector>

namespace psx::gpu {

// A pixel is known while no draw may have written it since an upload, fill or copy of known pixels did, or since a
// read resolved it from the image, or while the mirror can draw it itself (drew); a drawn pixel holds whatever the
// mirror last knew and is answered elsewhere. A pending pixel is a drawn one the record in progress may have written,
// which no image holds yet.
class VramMirror final : public VramReader {
public:
  VramMirror();

  // psx-spx GP0(A0h) over `upload`'s rect, under GP0(E6h): a pixel whose mask bit is set stays when the upload checks
  // it.
  void upload(const present::VramUpload &upload, std::span<const std::uint16_t> pixels);
  // psx-spx GP0(02h): no mask test or mask set; rows of the skipped parity stay.
  void fill(const present::VramFill &fill);
  // psx-spx GP0(80h) under GP0(E6h), read and written 128 pixels at a time; a drawn source pixel lands drawn.
  void copy(const present::VramCopy &copy);
  // A draw of the record in progress may have written `rect`, clipped to its draw area.
  void drew(RecordRect rect);
  // `primitive` of the record in progress drew. A small opaque sprite of known 15-bit texels is drawn here too, so its
  // pixels stay known: a title that fogs its CLUTs by drawing them darker reads them without waiting for the image.
  void drew(const present::DrawPrimitive &primitive);
  // The record in progress was sealed: its draws are the image's to answer.
  void sealed();
  // Every pixel from `all` (1024x512), none drawn: a machine state's VRAM.
  void seed(std::span<const std::uint16_t> all);
  // `rect`'s drawn pixels take `pixels` (row-major, `rect`'s size) and are known again.
  void resolved(VramRect rect, std::span<const std::uint16_t> pixels);

  [[nodiscard]] bool anyDrawn(VramRect rect) const;
  [[nodiscard]] bool anyPending(VramRect rect) const;
  // All of VRAM, 1024x512; drawn pixels hold stale words.
  [[nodiscard]] std::span<const std::uint16_t> pixels() const {
    return pixels_;
  }
  // As written: drawn pixels hold stale words.
  std::span<const std::uint16_t> settled(VramRect /*rect*/) override {
    return pixels_;
  }
  // `rect` (wrapping at VRAM's edges) row-major into `out`; drawn pixels hold stale words.
  void read(VramRect rect, std::span<std::uint16_t> out) override;

private:
  // Every VRAM address wraps at the edges.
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
  void setDrawn(int x, int y, bool drawn, bool pending) {
    drawn_.set({wrapX(x), wrapY(y)}, drawn);
    pending_.set({wrapX(x), wrapY(y)}, pending);
  }
  [[nodiscard]] bool pendingAt(int x, int y) const {
    return pending_.test({wrapX(x), wrapY(y)});
  }
  // Draws `primitive` over `rect`, its drawn bounds, as the image does; false when the image must answer for it.
  bool drawSprite(const present::DrawPrimitive &primitive, const RecordRect &rect);
  // `rect`'s pixels (wrapping) known.
  void clearRect(VramRect rect);

  std::vector<std::uint16_t> pixels_;
  VramBitmap drawn_;
  VramBitmap pending_;
};

} // namespace psx::gpu
