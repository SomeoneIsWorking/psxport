#include "image_identity.h"

#include "guest_memory_map.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace psx::cpu {

ImageIdentity ImageCatalog::activate(std::string_view name, GuestAddressRange range, std::uint64_t contentIdentity) {
  const ImageIdentity identity{nextId_++, nextGeneration_++};
  changed();
  entries_.push_back({std::string(name), {range}, contentIdentity, identity});
  return identity;
}

std::size_t ImageCatalog::subtractRange(ImageIdentity identity, GuestAddressRange physicalRange) {
  if (!physicalRange.valid() || physicalRange.end > psx::kPhysicalMask + 1u) {
    throw std::invalid_argument("image range subtraction requires a valid physical range");
  }
  const auto entry = std::find_if(entries_.begin(), entries_.end(), [identity](const Entry &candidate) {
    return candidate.identity == identity;
  });
  if (entry == entries_.end()) {
    return 0u;
  }
  std::vector<GuestAddressRange> surviving;
  surviving.reserve(entry->ranges.size() + 1u);
  for (const GuestAddressRange part : entry->ranges) {
    if (part.end <= physicalRange.begin || part.begin >= physicalRange.end) {
      surviving.push_back(part);
      continue;
    }
    if (part.begin < physicalRange.begin) {
      surviving.push_back({part.begin, physicalRange.begin});
    }
    if (physicalRange.end < part.end) {
      surviving.push_back({physicalRange.end, part.end});
    }
  }
  entry->ranges = std::move(surviving);
  const std::size_t count = entry->ranges.size();
  if (count == 0) {
    retire(entry);
  }
  changed();
  return count;
}

bool ImageCatalog::deactivate(ImageIdentity identity) {
  const auto entry = std::find_if(entries_.begin(), entries_.end(), [identity](const Entry &candidate) {
    return candidate.identity == identity;
  });
  if (entry == entries_.end()) {
    return false;
  }
  retire(entry);
  changed();
  return true;
}

std::optional<ImageIdentity> ImageCatalog::resolve(std::uint32_t guestAddress) const {
  const std::uint32_t physical = psx::physical(guestAddress);
  // Later activations have residency precedence. This allows a relocatable
  // module to cover part of a still-resident executable and makes unload
  // reveal the underlying image again without address-only collisions.
  for (auto entry = entries_.rbegin(); entry != entries_.rend(); ++entry) {
    if (std::none_of(entry->ranges.begin(), entry->ranges.end(), [physical](GuestAddressRange range) {
          return range.containsPhysical(physical);
        })) {
      continue;
    }
    return entry->identity;
  }
  return std::nullopt;
}

std::optional<ImageIdentity> ImageCatalog::resolve(GuestAddressRange physicalRange) const {
  if (!physicalRange.valid() || physicalRange.end > psx::kPhysicalMask + 1u) {
    return std::nullopt;
  }
  for (auto entry = entries_.rbegin(); entry != entries_.rend(); ++entry) {
    for (const GuestAddressRange part : entry->ranges) {
      if (part.end <= physicalRange.begin || part.begin >= physicalRange.end) {
        continue;
      }
      // The newest overlap owns at least one requested byte. Unless one surviving fragment owns
      // all of them, the range crosses a residency boundary or an uncovered gap.
      if (part.begin <= physicalRange.begin && part.end >= physicalRange.end) {
        return entry->identity;
      }
      return std::nullopt;
    }
  }
  return std::nullopt;
}

std::size_t ImageCatalog::activeCount() const {
  return entries_.size();
}

std::vector<ImageDescription> ImageCatalog::activeResidencies() const {
  std::vector<ImageDescription> active;
  for (const Entry &entry : entries_) {
    active.push_back({entry.name, entry.contentIdentity, entry.ranges});
  }
  return active;
}

void ImageCatalog::adopt(std::span<const ImageDescription> residencies) {
  const auto same = [](const Entry &entry, const ImageDescription &residency) {
    return entry.name == residency.name && entry.contentIdentity == residency.contentIdentity &&
           entry.ranges == residency.ranges;
  };
  std::size_t kept = 0;
  while (kept < entries_.size() && kept < residencies.size() && same(entries_[kept], residencies[kept])) {
    kept++;
  }
  while (entries_.size() > kept) {
    retire(entries_.end() - 1);
  }
  for (const ImageDescription &residency : residencies.subspan(kept)) {
    entries_.push_back({residency.name, residency.ranges, residency.contentIdentity, {nextId_++, nextGeneration_++}});
  }
  changed();
}

std::optional<ImageDescription> ImageCatalog::describe(ImageIdentity identity) const {
  for (const std::vector<Entry> *held : {&entries_, &retired_}) {
    for (const Entry &entry : *held) {
      if (entry.identity == identity) {
        return ImageDescription{entry.name, entry.contentIdentity, entry.ranges};
      }
    }
  }
  return std::nullopt;
}

void ImageCatalog::retire(std::vector<Entry>::iterator entry) {
  retired_.push_back(std::move(*entry));
  entries_.erase(entry);
}

std::uint64_t ImageCatalog::revision() const {
  return revision_;
}

} // namespace psx::cpu
