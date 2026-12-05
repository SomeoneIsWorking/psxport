// unr_table.h — the GTE divider's unsigned Newton-Raphson seed table, as psx-spx gives it.
#pragma once

#include <array>
#include <cstdint>

namespace psx::gte {

inline constexpr std::size_t kUnrEntries = 0x101;

[[nodiscard]] constexpr std::array<std::uint8_t, kUnrEntries> buildUnrTable() {
  std::array<std::uint8_t, kUnrEntries> table{};
  for (std::uint32_t i = 0; i < kUnrEntries; ++i) {
    const std::int32_t seed = static_cast<std::int32_t>(((0x40000u / (i + 0x100u)) + 1u) / 2u) - 0x101;
    table[i] = static_cast<std::uint8_t>(seed < 0 ? 0 : seed);
  }
  return table;
}

inline constexpr std::array<std::uint8_t, kUnrEntries> kUnrTable = buildUnrTable();

} // namespace psx::gte
