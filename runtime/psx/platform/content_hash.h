// content_hash.h — ContentHash: FNV-1a over byte runs, eight bytes a step, for identity and divergence checks.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace psx::platform {

class ContentHash {
public:
  // Runs fed in order hash as their concatenation's chunks.
  ContentHash &add(std::span<const std::uint8_t> bytes) {
    std::size_t i = 0;
    for (; i + sizeof(std::uint64_t) <= bytes.size(); i += sizeof(std::uint64_t)) {
      std::uint64_t word = 0;
      std::memcpy(&word, bytes.data() + i, sizeof word);
      hash_ = (hash_ ^ word) * kPrime;
    }
    for (; i < bytes.size(); ++i) {
      hash_ = (hash_ ^ bytes[i]) * kPrime;
    }
    return *this;
  }
  [[nodiscard]] std::uint64_t value() const {
    return hash_;
  }
  [[nodiscard]] static std::uint64_t of(std::span<const std::uint8_t> bytes) {
    return ContentHash().add(bytes).value();
  }

private:
  static constexpr std::uint64_t kPrime = 0x100000001B3ull;
  std::uint64_t hash_ = 0xCBF29CE484222325ull;
};

} // namespace psx::platform
