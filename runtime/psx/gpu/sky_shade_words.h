// sky_shade_words.h — a present::SkyShade as Sky op words and as the host GP0 words a title draws it with.
#pragma once

#include "frame_record.h"
#include "record_raster_setup.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace psx::gpu {

class SkyShadeWords {
public:
  // Words kSkyView..kSkyZenithElevation of `shade`'s op (RecordSkyField), its centre still in drawing coordinates.
  static RecordOp op(const present::SkyShade &shade);
  static present::SkyShade fromOp(const RecordOp &op, std::uint32_t polygons);

  // As GP0 words the device runs as NOPs (opcode 0): a header naming its polygons, then each op word's two halves.
  static constexpr std::size_t kGp0Words = 1 + 2 * (kRecordOpWords - 1);
  static std::array<std::uint32_t, kGp0Words> gp0(const present::SkyShade &shade);
  [[nodiscard]] static bool startsGp0(std::uint32_t word);
  [[nodiscard]] static bool continuesGp0(std::uint32_t word);
  // The shade `words` begins with, or nothing when they do not begin with a whole one.
  static std::optional<present::SkyShade> fromGp0(std::span<const std::uint32_t> words);
};

} // namespace psx::gpu
