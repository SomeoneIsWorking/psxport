// lava_lattice.h — the lattice under lava.glsl's noise, as a texture: worked out in the shader it was nine tenths of
// the lava's cost.
#pragma once

#include "pixel_size.h"

#include <cstdint>
#include <vector>

namespace psx::render {

// kLavaPoints x kLavaPoints lattice points a layer, layers left to right and then down.
inline constexpr int kLavaPoints = 128;
inline constexpr present::PixelSize kLavaLatticeSize{kLavaPoints * 8, kLavaPoints * 4};

// RGBA8: each point's value, then those of the points right of it, below it and both; lava.glsl's lavaFace reads it.
std::vector<std::uint8_t> lavaLattice();

} // namespace psx::render
