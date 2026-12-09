#include "vertex_places.h"

#include <bit>

namespace psx::cpu {

void VertexPlaces::track(bool on) {
  if (on == tracking_) {
    return;
  }
  tracking_ = on;
  carriedMask_ = 0;
  if (!on) {
    std::vector<std::uint64_t>().swap(placed_);
    placedWords_ = nullptr;
    std::vector<Stored>().swap(stored_);
    std::vector<std::uint64_t>().swap(translated_);
    translations_.reset();
    std::vector<std::uint32_t>().swap(keptRun_);
  }
}

void VertexPlaces::note(std::uint32_t address, std::uint32_t word, const NotedPlace &noted) {
  const std::uint32_t at = slot(address);
  if (!tracking_ || at == kNoSlot) {
    return;
  }
  if (placed_.empty()) {
    allocate();
  }
  // An unplaced slot's entry is never read; one placed when the run began was kept when it was unplaced.
  if (placed(at)) {
    keep(stored_[at]);
  }
  stored_[at] = {.word = word, .placed = {.place = noted.place, .site = noted.site}};
  if (noted.translation.carried != 0 || translated(at)) {
    noteTranslation(at, noted.translation);
  }
  keepBits(at / 64u);
  placed_[at / 64u] |= std::uint64_t{1} << (at % 64u);
}

void VertexPlaces::noteTranslation(std::uint32_t at, const GteTranslationDepth &translation) {
  if (translated_.empty()) {
    translated_.resize(placed_.size());
    // An entry is read for its value only under a set bit, so the others stay untouched pages.
    translations_ = std::make_unique_for_overwrite<GteTranslationDepth[]>(kSlots);
  }
  const std::uint64_t bit = std::uint64_t{1} << (at % 64u);
  keep(translated_[at / 64u]);
  if (translation.carried == 0) {
    translated_[at / 64u] &= ~bit;
    return;
  }
  keep(translations_[at]);
  translations_[at] = translation;
  translated_[at / 64u] |= bit;
}

void VertexPlaces::allocate() {
  if (placed_.empty()) {
    placed_.resize((kSlots + 63u) / 64u);
    placedWords_ = placed_.data();
    keptRun_.resize(placed_.size());
    stored_.resize(kSlots);
  }
}

void VertexPlaces::keepPlaces(std::uint32_t address, std::uint32_t bytes) {
  const std::uint32_t first = slot(address);
  const std::uint32_t last = slot(address + bytes - 1u);
  if (!tracking_ || bytes == 0 || first == kNoSlot || last == kNoSlot || last < first) {
    return;
  }
  allocate();
  rollback_.keep(&stored_[first], (last - first + 1u) * sizeof(Stored));
  // A bit word is kept whole, with its neighbours' bits.
  rollback_.keep(&placed_[first / 64u], (last / 64u - first / 64u + 1u) * sizeof(std::uint64_t));
  if (!translated_.empty()) {
    rollback_.keep(&translated_[first / 64u], (last / 64u - first / 64u + 1u) * sizeof(std::uint64_t));
    rollback_.keep(&translations_[first], (last - first + 1u) * sizeof(GteTranslationDepth));
  }
}

void VertexPlaces::keepBits(std::uint32_t index) {
  if (rollback_.armed() && keptRun_[index] != rollback_.run()) {
    keep(placed_[index]);
    keptRun_[index] = rollback_.run();
  }
}

void VertexPlaces::keepCarried() {
  if (rollback_.armed() && carriedKeptRun_ != rollback_.run()) {
    keep(carried_);
    keep(carriedMask_);
    keep(loadedMask_);
    carriedKeptRun_ = rollback_.run();
  }
}

void VertexPlaces::unplace(std::uint32_t at) {
  keep(stored_[at]);
  keepBits(at / 64u);
  placed_[at / 64u] &= ~(std::uint64_t{1} << (at % 64u));
}

void VertexPlaces::forgetSpan(std::uint32_t address, std::uint32_t bytes) {
  const std::uint32_t first = slot(address);
  const std::uint32_t last = slot(address + bytes - 1u);
  if (first != kNoSlot && last != kNoSlot && last >= first &&
      last - first == ((address + bytes - 1u) >> 2u) - (address >> 2u)) {
    // Contiguous slots: whole bit words at a time.
    for (std::uint32_t index = first / 64u; index <= last / 64u; ++index) {
      const std::uint32_t low = index == first / 64u ? first % 64u : 0u;
      const std::uint32_t high = index == last / 64u ? last % 64u : 63u;
      const std::uint64_t mask = (~std::uint64_t{0} >> (63u - high)) & (~std::uint64_t{0} << low);
      if (const std::uint64_t cleared = placed_[index] & mask; cleared != 0) {
        if (rollback_.armed()) {
          for (std::uint64_t bits = cleared; bits != 0; bits &= bits - 1u) {
            keep(stored_[index * 64u + static_cast<std::uint32_t>(std::countr_zero(bits))]);
          }
        }
        keepBits(index);
        placed_[index] &= ~cleared;
      }
    }
    return;
  }
  for (std::uint32_t word = address & ~3u; word < address + bytes; word += 4u) {
    if (const std::uint32_t at = slot(word); at != kNoSlot && placed(at)) {
      unplace(at);
    }
  }
}

void VertexPlaces::loadedPlaced(std::uint32_t reg, const std::optional<NotedPlace> &noted, std::uint32_t word) {
  if (!noted) {
    drop(reg);
    return;
  }
  carry(reg, word, *noted);
  loadedMask_ |= 1u << reg;
}

void VertexPlaces::sortFaces(const FaceSort &sort) {
  if (std::ranges::find(faceSorts_, sort.function, &FaceSort::function) != faceSorts_.end()) {
    return;
  }
  faceSorts_.push_back(sort);
  faceLoadMask_ |= opcodeBit(sort.faceLoad);
}

void VertexPlaces::faceLoaded(const LoadedWord &load) {
  const auto sort = std::ranges::find_if(faceSorts_, [&](const FaceSort &each) {
    return each.function == load.function && each.faceLoad == load.opcode;
  });
  if (sort == faceSorts_.end()) {
    return;
  }
  keepFace();
  face_ = {.function = load.function, .nearerSlots = static_cast<float>(sort->slots(load.word)), .bin = sort->bin};
}

void VertexPlaces::endFace() {
  if (face_.function != 0) {
    keepFace();
    face_ = {};
  }
}

NotedPlace VertexPlaces::inFace(const NotedPlace &noted) const {
  NotedPlace moved = noted;
  if (moved.place.z <= 0.0f) {
    return moved;
  }
  const float nearer = face_.nearerSlots * (face_.bin + moved.place.back);
  // A face sorted to or behind the eye has no depth, so it draws in slot order.
  const float depth = moved.place.z + moved.place.nearer;
  moved.place.z = std::max(moved.place.z - nearer, 0.0f);
  moved.place.nearer = depth - moved.place.z;
  // What the guest draws after the face meets it at its own depth.
  moved.place.back += nearer;
  return moved;
}

void VertexPlaces::keepFace() {
  if (rollback_.armed() && faceKeptRun_ != rollback_.run()) {
    keep(face_);
    faceKeptRun_ = rollback_.run();
  }
}

void VertexPlaces::carry(std::uint32_t reg, std::uint32_t word, const NotedPlace &noted) {
  if (!tracking_ || reg == kZero) {
    return;
  }
  keepCarried();
  carried_[reg] = {.word = word, .noted = noted};
  carriedMask_ |= 1u << reg;
  loadedMask_ &= ~(1u << reg);
}

void VertexPlaces::drop(std::uint32_t reg) {
  if (!carries(reg)) {
    return;
  }
  keepCarried();
  carriedMask_ &= ~(1u << reg);
}

} // namespace psx::cpu
