// gte_place_words.h — a GtePlace as the six words the `gteops` channel writes and tools/oracle/gte_compare reads.
#pragma once

#include "gte_state.h"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>

namespace psx::cpu {

inline constexpr std::size_t kPlaceWordCount = 6;

[[nodiscard]] inline std::array<std::uint32_t, kPlaceWordCount> placeWords(const GtePlace &place) {
  return {std::bit_cast<std::uint32_t>(place.x),
          std::bit_cast<std::uint32_t>(place.y),
          std::bit_cast<std::uint32_t>(place.z),
          std::bit_cast<std::uint32_t>(place.back),
          place.model,
          std::bit_cast<std::uint32_t>(place.nearer)};
}

[[nodiscard]] inline GtePlace placeFromWords(const std::uint32_t *words) {
  return GtePlace{std::bit_cast<float>(words[0]),
                  std::bit_cast<float>(words[1]),
                  std::bit_cast<float>(words[2]),
                  std::bit_cast<float>(words[3]),
                  words[4],
                  std::bit_cast<float>(words[5])};
}

} // namespace psx::cpu
