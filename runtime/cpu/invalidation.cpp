#include "invalidation.h"

#include "core.h"
#include "guest_memory_map.h"
#include "guest_executor.h"

#include <algorithm>

namespace psx::cpu {
namespace {

constexpr std::uint64_t kPhysicalAddressSpaceSize = std::uint64_t{kPhysicalMask} + 1u;

void invalidatePhysicalSegment(Core &core, std::uint32_t begin, std::uint32_t length, ExecutableWriteSource source) {
  if (length == 0) {
    return;
  }
  const std::uint32_t alignedBegin = begin & ~3u;
  const std::uint64_t end = static_cast<std::uint64_t>(begin) + length;
  const auto alignedEnd = static_cast<std::uint32_t>((end + 3u) & ~std::uint64_t{3u});
  core.executor().invalidate({alignedBegin, alignedEnd}, source);
}

} // namespace

void notifyExecutableWrite(Core &core, GuestAddressRange range, ExecutableWriteSource source) {
  // Interpreted code is read from guest memory as it runs, so only translated blocks can go stale.
  if (!core.executor().translates() || range.end <= range.begin) {
    return;
  }
  const std::uint64_t length = static_cast<std::uint64_t>(range.end) - range.begin;
  if (length >= kPhysicalAddressSpaceSize) {
    core.executor().invalidateAll(source);
    return;
  }

  const std::uint32_t begin = physical(range.begin);
  const std::uint64_t firstLength = std::min(length, kPhysicalAddressSpaceSize - begin);
  invalidatePhysicalSegment(core, begin, static_cast<std::uint32_t>(firstLength), source);
  const std::uint64_t remaining = length - firstLength;
  if (remaining != 0) {
    invalidatePhysicalSegment(core, 0, static_cast<std::uint32_t>(remaining), source);
  }
}

} // namespace psx::cpu
