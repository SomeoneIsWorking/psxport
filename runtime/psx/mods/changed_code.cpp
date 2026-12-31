#include "changed_code.h"

#include <algorithm>

namespace psx::mods {
namespace {

// No function of these games is longer; one that seems so is data.
constexpr std::uint32_t kLongest = 0x10000u;

// The byte past the function at `begin` of `code`: its last `jr ra` that no branch of it jumps beyond, and the delay
// slot after.
std::uint32_t endOf(const std::vector<std::uint8_t> &code, std::uint32_t begin) {
  const auto last = static_cast<std::uint32_t>(std::min<std::size_t>(code.size(), std::size_t{begin} + kLongest));
  std::uint32_t reached = begin; // the furthest place a branch goes to
  for (std::uint32_t at = begin; at + 8u <= last; at += 4u) {
    const std::uint32_t word =
        code[at] | (code[at + 1u] << 8) | (code[at + 2u] << 16) | (static_cast<std::uint32_t>(code[at + 3u]) << 24);
    const std::uint32_t op = word >> 26;
    const bool branch = op == 1u || (op >= 4u && op <= 7u) || (op >= 16u && op <= 19u && ((word >> 21) & 31u) == 8u);
    if (branch) {
      const std::int64_t to = std::int64_t{at} + 4 + (static_cast<std::int16_t>(word & 0xFFFFu) * std::int64_t{4});
      if (to > reached && to < last) {
        reached = static_cast<std::uint32_t>(to);
      }
      continue;
    }
    if (word == 0x03E00008u && at + 4u >= reached) { // jr ra
      return at + 8u;
    }
  }
  return last;
}

} // namespace

bool ChangedCode::function(std::uint32_t entry) const {
  const std::uint32_t place = entry & 0x1FFFFFFFu;
  if (edits_ == nullptr || place < base_) {
    return false;
  }
  const std::uint32_t begin = place - base_ + fileAt_;
  return begin < original_.size() && edits_->changes(path_, begin, endOf(original_, begin));
}

} // namespace psx::mods
