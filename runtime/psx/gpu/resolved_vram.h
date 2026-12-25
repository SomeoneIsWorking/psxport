// resolved_vram.h — class ResolvedVram: VRAM answered from the mirror, drawn pixels resolved from the image.
#pragma once

#include "device_vram.h"
#include "drawn_pixels.h"
#include "gp0_record_tap.h"
#include "vram_mirror.h"

#include <cstdint>
#include <span>
#include <vector>

namespace psx::gpu {

// A read of pixels a draw may have written resolves them once through DrawnPixels; the mirror keeps them until a
// draw writes them again. One the image cannot answer gives what the mirror last knew, and the next read asks again.
class ResolvedVram final : public VramReader {
public:
  ResolvedVram(VramMirror &mirror, const Gp0RecordTap &tap) : mirror_(mirror), tap_(tap) {}

  void useDrawnPixels(DrawnPixels *drawn) {
    drawn_ = drawn;
  }

  std::span<const std::uint16_t> settled(VramRect rect) override;
  void read(VramRect rect, std::span<std::uint16_t> out) override;

private:
  // Resolves `rect`'s drawn pixels, split where it wraps VRAM's edges.
  void resolve(VramRect rect);
  void resolvePiece(VramRect rect);

  VramMirror &mirror_;
  const Gp0RecordTap &tap_;
  DrawnPixels *drawn_ = nullptr;
  std::vector<std::uint16_t> resolving_;
  bool told_ = false; // an unanswered read, once a run
};

} // namespace psx::gpu
