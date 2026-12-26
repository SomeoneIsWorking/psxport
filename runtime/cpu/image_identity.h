#pragma once

#include "dispatch_epoch.h"
#include "guest_address_range.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace psx::cpu {

struct ImageIdentity {
  std::uint64_t id = 0;
  std::uint64_t generation = 0;

  friend constexpr bool operator==(ImageIdentity lhs, ImageIdentity rhs) {
    return lhs.id == rhs.id && lhs.generation == rhs.generation;
  }
};

// What a residency is, independent of when it was loaded: its name, the identity of its bytes, and
// the physical ranges it still covers (an activation's range minus every subtraction since).
struct ImageDescription {
  std::string name;
  std::uint64_t contentIdentity = 0;
  std::vector<GuestAddressRange> ranges;
};

struct NativeKey {
  ImageIdentity image;
  std::uint32_t address = 0;

  friend constexpr bool operator==(NativeKey lhs, NativeKey rhs) {
    return lhs.image == rhs.image && lhs.address == rhs.address;
  }
};

class ImageCatalog {
public:
  explicit ImageCatalog(DispatchEpoch &dispatchEpoch) : dispatchEpoch_(dispatchEpoch) {}

  ImageIdentity activate(std::string_view name, GuestAddressRange range, std::uint64_t contentIdentity);
  bool deactivate(ImageIdentity identity);
  // Remove written physical bytes from one authenticated generation without changing the identity
  // of its untouched fragments. Returns the count of surviving disjoint ranges.
  std::size_t subtractRange(ImageIdentity identity, GuestAddressRange physicalRange);
  std::optional<ImageIdentity> resolve(std::uint32_t guestAddress) const;
  // Physical half-open ranges resolve only when one active residency owns every
  // byte. Empty, invalid, and virtual-alias ranges do not resolve.
  std::optional<ImageIdentity> resolve(GuestAddressRange physicalRange) const;
  std::size_t activeCount() const;
  // Every active residency, oldest first: later ones take precedence.
  std::vector<ImageDescription> activeResidencies() const;
  // Makes `residencies` (oldest first) the active set: the live prefix that matches is kept, every other live
  // residency is deactivated and the rest activated afresh (a loaded state's images).
  void adopt(std::span<const ImageDescription> residencies);
  std::optional<ImageDescription> describe(ImageIdentity identity) const;
  // Advances on every activation, deactivation and subtraction, so a cache of address residency can
  // tell that it is stale without re-resolving every address.
  std::uint64_t revision() const;

private:
  struct Entry {
    std::string name;
    std::vector<GuestAddressRange> ranges;
    std::uint64_t contentIdentity = 0;
    ImageIdentity identity;
  };

  void changed() {
    ++revision_;
    dispatchEpoch_.advance();
  }

  void retire(std::vector<Entry>::iterator entry);

  DispatchEpoch &dispatchEpoch_;
  std::vector<Entry> entries_; // the active residencies, oldest first: `resolve` walks them on every host dispatch
  std::vector<Entry> retired_; // the inactive ones, kept only for `describe`
  std::uint64_t nextId_ = 1;
  std::uint64_t nextGeneration_ = 1;
  std::uint64_t revision_ = 0;
};

} // namespace psx::cpu
