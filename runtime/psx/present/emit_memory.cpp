#include "emit_memory.h"

#include "gp0_primitive_decode.h"
#include "guest_memory_map.h"

#include <lucent/log.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstring>
#include <iterator>
#include <tuple>
#include <utility>

namespace psx::present {

namespace {

std::uint32_t wordOf(std::uint32_t kseg0) {
  return kseg0 & ~3u;
}

// The word holding `kseg0`, counted from the word holding `base`.
std::size_t wordIndex(std::uint32_t base, std::uint32_t kseg0) {
  return (wordOf(kseg0) - wordOf(base)) / 4u;
}

// The words a span of `bytes` at `base` touches.
std::size_t wordCount(std::uint32_t base, std::size_t bytes) {
  return wordIndex(base, base + static_cast<std::uint32_t>(bytes) + 3u);
}

} // namespace

void HostMemory::clear() {
  for (Held &held : ranges_) {
    spares_.push_back(std::move(held.bytes));
    if (held.places.capacity() != 0) {
      placeSpares_.push_back(std::move(held.places));
    }
  }
  ranges_.clear();
  lastRange_ = nullptr;
}

HostMemory::Range HostMemory::takeBuffer(std::size_t size) {
  // The smallest spare that holds `size`, else the largest, which grows.
  auto best = spares_.end();
  for (auto spare = spares_.begin(); spare != spares_.end(); ++spare) {
    if (best == spares_.end()) {
      best = spare;
    } else if (spare->capacity() >= size) {
      if (best->capacity() < size || spare->capacity() < best->capacity()) {
        best = spare;
      }
    } else if (best->capacity() < size && spare->capacity() > best->capacity()) {
      best = spare;
    }
  }
  Range buffer;
  if (best != spares_.end()) {
    buffer = std::move(*best);
    spares_.erase(best);
  }
  buffer.assign(size, std::byte{0});
  return buffer;
}

const HostMemory::Held *HostMemory::find(std::uint32_t address) const {
  const std::uint32_t at = kseg0Address(address);
  if (lastRange_ != nullptr && at - lastRange_->base < lastRange_->bytes.size()) {
    return lastRange_;
  }
  const auto next = std::upper_bound(ranges_.begin(), ranges_.end(), at, [](std::uint32_t a, const Held &held) {
    return a < held.base;
  });
  if (next == ranges_.begin()) {
    return nullptr;
  }
  const auto held = std::prev(next);
  if (at - held->base >= held->bytes.size()) {
    return nullptr;
  }
  lastRange_ = &*held;
  return lastRange_;
}

HostMemory::Held *HostMemory::find(std::uint32_t address) {
  return const_cast<Held *>(std::as_const(*this).find(address));
}

HostMemory::Places &HostMemory::placesOf(Held &held) {
  if (held.places.empty()) {
    if (!placeSpares_.empty()) {
      held.places = std::move(placeSpares_.back());
      placeSpares_.pop_back();
    }
    held.places.assign(wordCount(held.base, held.bytes.size()), std::nullopt);
  }
  return held.places;
}

std::byte *HostMemory::place(std::uint32_t base, std::uint32_t size) {
  lastRange_ = nullptr;
  std::uint32_t mergedBase = base;
  std::uint32_t mergedEnd = base + size;
  auto first = std::lower_bound(ranges_.begin(), ranges_.end(), base, [](const Held &held, std::uint32_t a) {
    return held.base < a;
  });
  if (first != ranges_.begin() && std::prev(first)->base + std::prev(first)->bytes.size() >= base) {
    first = std::prev(first);
  }
  auto last = first;
  while (last != ranges_.end() && last->base <= mergedEnd) {
    mergedBase = std::min(mergedBase, last->base);
    mergedEnd = std::max(mergedEnd, last->base + static_cast<std::uint32_t>(last->bytes.size()));
    ++last;
  }
  if (first == last || first->base != mergedBase || std::next(first) != last ||
      first->bytes.size() != mergedEnd - mergedBase) {
    Held merged{mergedBase, takeBuffer(mergedEnd - mergedBase), {}};
    for (auto held = first; held != last; ++held) {
      std::copy(held->bytes.begin(), held->bytes.end(), merged.bytes.begin() + (held->base - mergedBase));
      if (!held->places.empty()) {
        Places &places = placesOf(merged);
        std::copy(held->places.begin(), held->places.end(), places.begin() + wordIndex(mergedBase, held->base));
        placeSpares_.push_back(std::move(held->places));
      }
      spares_.push_back(std::move(held->bytes));
    }
    first = ranges_.erase(first, last);
    first = ranges_.insert(first, std::move(merged));
  }
  return first->bytes.data() + (base - mergedBase);
}

void HostMemory::forgetPlaces(Held &held, std::uint32_t kseg0, std::uint32_t size) {
  if (held.places.empty() || size == 0) {
    return;
  }
  const auto from = held.places.begin() + static_cast<std::ptrdiff_t>(wordIndex(held.base, kseg0));
  const auto to = held.places.begin() + static_cast<std::ptrdiff_t>(wordIndex(held.base, kseg0 + size + 3u));
  std::fill(from, to, std::nullopt);
}

void HostMemory::provide(std::uint32_t address, std::span<const std::byte> bytes) {
  const auto size = static_cast<std::uint32_t>(bytes.size());
  std::memcpy(place(kseg0Address(address), size), bytes.data(), bytes.size());
  forgetPlaces(*find(address), kseg0Address(address), size);
}

void HostMemory::zero(std::uint32_t address, std::uint32_t size) {
  std::memset(place(kseg0Address(address), size), 0, size);
  forgetPlaces(*find(address), kseg0Address(address), size);
}

bool HostMemory::read(std::uint32_t address, void *out, std::uint32_t size) const {
  const Held *held = find(address);
  if (held == nullptr) {
    return false;
  }
  const std::uint32_t offset = kseg0Address(address) - held->base;
  const auto within = static_cast<std::uint32_t>(held->bytes.size()) - offset;
  if (size > within) {
    tellStray("read", address, size);
    std::memset(out, 0, size);
    size = within;
  }
  std::memcpy(out, held->bytes.data() + offset, size);
  return true;
}

void HostMemory::readPlaces(std::uint32_t address, std::span<gte::WordPlace> out) const {
  const Held *held = find(address);
  if (held == nullptr || held->places.empty()) {
    std::fill(out.begin(), out.end(), std::nullopt);
    return;
  }
  const std::size_t first = wordIndex(held->base, kseg0Address(address));
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = first + i < held->places.size() ? held->places[first + i] : std::nullopt;
  }
}

void HostMemory::fallThrough(Core &guest, std::uint32_t address, void *out, std::uint32_t size) const {
  if (size == 1) {
    const std::uint8_t value = guest.mem_r8(address);
    std::memcpy(out, &value, size);
  } else if (size == 2) {
    const std::uint16_t value = guest.mem_r16(address);
    std::memcpy(out, &value, size);
  } else {
    const std::uint32_t value = guest.mem_r32(address);
    std::memcpy(out, &value, size);
  }
}

void HostMemory::tellStray(std::string_view what, std::uint32_t address, std::uint32_t size) const {
  static std::atomic<bool> told{false};
  if (!told.exchange(true)) {
    lucent::error("emit-memory", "a {}-byte {} at 0x{:08X} leaves the host ranges of its render", size, what, address);
  }
}

HostMemory::Held *HostMemory::writableRange(std::uint32_t address, std::uint32_t size) {
  Held *held = find(address);
  if (held == nullptr || kseg0Address(address) - held->base + size > held->bytes.size()) {
    tellStray("write", address, size);
    return nullptr;
  }
  return held;
}

void HostMemory::write(std::uint32_t address, const void *in, std::uint32_t size) {
  Held *range = writableRange(address, size);
  if (range == nullptr) {
    return;
  }
  const std::uint32_t at = kseg0Address(address);
  std::memcpy(range->bytes.data() + (at - range->base), in, size);
  forgetPlaces(*range, at, size);
}

void HostMemory::writeVertex(std::uint32_t address, const gte::ProjectedVertex &vertex) {
  const std::uint32_t word = vertex.word();
  Held *range = writableRange(address, sizeof(word));
  if (range == nullptr) {
    return;
  }
  const std::uint32_t at = kseg0Address(address);
  std::memcpy(range->bytes.data() + (at - range->base), &word, sizeof(word));
  placesOf(*range)[wordIndex(range->base, at)] = vertex.place();
}

std::span<const std::byte> HostMemory::view(std::uint32_t address, std::uint32_t size) const {
  const Held *held = find(address);
  const std::uint32_t offset = held != nullptr ? kseg0Address(address) - held->base : 0u;
  if (held == nullptr || offset + size > held->bytes.size()) {
    tellStray("view", address, size);
    zeroes_.assign(size, std::byte{0});
    return zeroes_;
  }
  return std::span<const std::byte>(held->bytes).subspan(offset, size);
}

void EmitMemory::storeWords(std::uint32_t address,
                            std::span<const std::uint32_t> words,
                            std::span<const WordVertex> vertices) const {
  const std::span<const std::uint8_t> bytes(reinterpret_cast<const std::uint8_t *>(words.data()), words.size_bytes());
  if (host_ != nullptr) {
    host_->write(address, bytes.data(), static_cast<std::uint32_t>(bytes.size()));
  } else if (core_->storeWatch.armed()) {
    // A watch sees the words as a body storing them one by one would.
    for (std::size_t i = 0; i < words.size(); ++i) {
      core_->mem_w32(address + static_cast<std::uint32_t>(i * 4u), words[i]);
    }
  } else {
    core_->mem_write(address, bytes, cpu::ExecutableWriteSource::MappedStore);
  }
  for (const WordVertex &v : vertices) {
    keepPlace(address + v.index * 4u, v.vertex);
  }
}

void EmitMemory::readWords(std::uint32_t address, std::span<std::uint32_t> out) const {
  if (host_ != nullptr && host_->read(address, out.data(), static_cast<std::uint32_t>(out.size_bytes()))) {
    return;
  }
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = mem_r32(address + 4u * static_cast<std::uint32_t>(i));
  }
}

std::uint32_t EmitMemory::placingSite(std::uint32_t address, std::span<const std::uint32_t> words) const {
  if (host_ != nullptr) {
    return 0;
  }
  std::optional<std::uint32_t> site;
  for (std::size_t i = 0; i < words.size(); i++) {
    const cpu::PlacedWord *noted = core_->vertexPlaces.find(address + static_cast<std::uint32_t>(i * 4u), words[i]);
    if (!noted) {
      continue;
    }
    if (site && *site != noted->site) {
      return 0;
    }
    site = noted->site;
  }
  return site.value_or(0u);
}

std::uint32_t EmitMemory::placeWords(std::uint32_t address,
                                     std::span<const std::uint32_t> stored,
                                     std::span<const std::uint32_t> drawn,
                                     std::span<gte::WordPlace> out) const {
  if (host_ != nullptr) {
    host_->readPlaces(address, out);
    for (std::size_t i = 0; i < out.size(); i++) {
      if (drawn[i] != stored[i]) {
        out[i] = std::nullopt;
      }
    }
    return 0;
  }
  std::fill(out.begin(), out.end(), std::nullopt);
  std::optional<std::uint32_t> site;
  bool mixed = false;
  gpu::forEachPlacedWord(stored, [&](std::size_t i) {
    const cpu::PlacedWord *noted = core_->vertexPlaces.find(address + static_cast<std::uint32_t>(i * 4u), stored[i]);
    if (!noted) {
      return;
    }
    mixed = mixed || (site && *site != noted->site);
    site = noted->site;
    if (drawn[i] == stored[i]) {
      out[i] = noted->place;
    }
  });
  return mixed ? 0u : site.value_or(0u);
}

void EmitMemory::readPlaces(std::uint32_t address, std::span<gte::WordPlace> out) const {
  if (host_ != nullptr) {
    host_->readPlaces(address, out);
    return;
  }
  for (std::size_t i = 0; i < out.size(); i++) {
    const std::uint32_t word = address + static_cast<std::uint32_t>(i * 4u);
    const cpu::PlacedWord *noted = core_->vertexPlaces.find(word, core_->mem_r32(word));
    out[i] = noted ? gte::WordPlace(noted->place) : std::nullopt;
  }
}

} // namespace psx::present
