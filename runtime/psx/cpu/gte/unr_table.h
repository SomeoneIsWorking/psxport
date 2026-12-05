// unr_table.h — the GTE divider's unsigned Newton-Raphson seed table, built as the hardware ROM holds it.
#pragma once

#include <array>
#include <cstdint>

namespace psx::gte {

inline constexpr std::size_t kUnrEntries = 0x101;

[[nodiscard]] constexpr std::array<std::uint8_t, kUnrEntries> buildUnrTable() {
  std::array<std::uint8_t, kUnrEntries> table{};
  for (std::uint32_t divisor = 0x8000; divisor < 0x10000; divisor += 0x80) {
    std::uint32_t xa = 512;
    for (int step = 1; step < 5; ++step) {
      xa = (xa * ((1024 * 512) - ((divisor >> 7) * xa))) >> 18;
    }
    table[(divisor >> 7) & 0xFF] = static_cast<std::uint8_t>(((xa + 1) >> 1) - 0x101);
  }
  // The index rounds up to 0x100 for divisors just under 0x10000.
  table[0x100] = table[0xFF];
  return table;
}

inline constexpr std::array<std::uint8_t, kUnrEntries> kUnrTable = buildUnrTable();

} // namespace psx::gte
