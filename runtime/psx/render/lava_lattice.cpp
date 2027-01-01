// lava_lattice.cpp — see lava_lattice.h.
#include "lava_lattice.h"

#include <array>
#include <cstddef>

namespace psx::render {
namespace {

struct LatticePoint {
  int x = 0;
  int y = 0;
  int layer = 0;
};

// A point's value, 0 to 255; a layer repeats at its edges.
std::uint8_t valueAt(LatticePoint point) {
  const auto x = static_cast<std::uint32_t>(point.x % kLavaPoints);
  const auto y = static_cast<std::uint32_t>(point.y % kLavaPoints);
  std::uint32_t h = (x * 0x8DA6B343U) ^ (y * 0xD8163841U) ^ (static_cast<std::uint32_t>(point.layer) * 0x9E3779B1U);
  h ^= h >> 16U;
  h *= 0x7FEB352DU;
  h ^= h >> 15U;
  h *= 0x846CA68BU;
  h ^= h >> 16U;
  return static_cast<std::uint8_t>(h >> 24U);
}

} // namespace

std::vector<std::uint8_t> lavaLattice() {
  constexpr int kAcross = kLavaLatticeSize.width / kLavaPoints;
  std::vector<std::uint8_t> texels;
  texels.reserve(static_cast<std::size_t>(kLavaLatticeSize.width) * static_cast<std::size_t>(kLavaLatticeSize.height) *
                 4);
  for (int row = 0; row < kLavaLatticeSize.height; ++row) {
    for (int column = 0; column < kLavaLatticeSize.width; ++column) {
      const int layer = (row / kLavaPoints * kAcross) + (column / kLavaPoints);
      for (const auto &[right, down] : std::array<std::array<int, 2>, 4>{{{0, 0}, {1, 0}, {0, 1}, {1, 1}}}) {
        texels.push_back(valueAt({column + right, row + down, layer}));
      }
    }
  }
  return texels;
}

} // namespace psx::render
