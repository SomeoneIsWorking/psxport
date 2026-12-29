// pack_hash.h — the hashes emulators name texture dumps by (plan 0319).
#pragma once

#include <cstdint>
#include <span>

namespace psx::platform {

// zlib's CRC-32.
std::uint32_t crc32Of(std::span<const std::uint8_t> bytes);
// XXH3, 64 bits, no seed.
std::uint64_t xxh3Of(std::span<const std::uint8_t> bytes);

} // namespace psx::platform
