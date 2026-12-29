#include "pack_hash.h"

#include <zlib.h>

#define XXH_INLINE_ALL
#include "../../../vendor/xxhash/xxhash.h"

namespace psx::platform {

std::uint32_t crc32Of(std::span<const std::uint8_t> bytes) {
  return static_cast<std::uint32_t>(::crc32(0, bytes.data(), static_cast<uInt>(bytes.size())));
}

std::uint64_t xxh3Of(std::span<const std::uint8_t> bytes) {
  return XXH3_64bits(bytes.data(), bytes.size());
}

} // namespace psx::platform
