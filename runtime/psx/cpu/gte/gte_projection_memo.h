// gte_projection_memo.h — corners RTPS/RTPT projected before, kept for a loop that projects shared vertices again.
#pragma once

#include "gte_registers.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>

namespace psx::cpu {

// A projection's results are a function of its vertex and the inputs `use` names alone, so a corner projected again
// under the same inputs takes them from here, bit for bit.
class ProjectionMemo {
public:
  // One projected corner's writes: MAC0-MAC3 and IR1-IR3 as words, SZ3, its SXY word, the FLAG bits it raised, H/SZ3
  // for the depth cue, and its place.
  struct Corner {
    std::array<std::uint32_t, 4> mac;
    std::array<std::uint32_t, 3> ir;
    std::uint16_t sz3;
    std::uint32_t sxy;
    std::uint32_t flags;
    std::uint32_t hDivSz;
    std::array<float, 3> place;
  };

  // Lookups answer only for what a projection reads besides its vertex: CR0-CR7, OFX, OFY and H in `control`, and
  // `mode` (the command's sf and lm and the place mode); other inputs forget every corner.
  void use(const std::uint32_t *control, std::uint32_t mode) {
    Inputs inputs;
    std::memcpy(inputs.camera.data(), control + gte::kRotation, sizeof inputs.camera);
    std::memcpy(inputs.screen.data(), control + gte::kOfx, sizeof inputs.screen);
    inputs.mode = mode;
    std::uint64_t differ = inputs.mode ^ inputs_.mode;
    for (std::size_t i = 0; i < inputs.camera.size(); ++i) {
      differ |= inputs.camera[i] ^ inputs_.camera[i];
    }
    for (std::size_t i = 0; i < inputs.screen.size(); ++i) {
      differ |= inputs.screen[i] ^ inputs_.screen[i];
    }
    if (differ == 0) {
      return;
    }
    inputs_ = inputs;
    if (++generation_ == 0) {
      entries_->fill({});
      generation_ = 1;
    }
  }
  [[nodiscard]] const Corner *find(std::uint64_t vertex) const {
    const Entry &entry = (*entries_)[slot(vertex)];
    return entry.generation == generation_ && entry.vertex == vertex ? &entry.corner : nullptr;
  }
  void keep(std::uint64_t vertex, const Corner &corner) {
    (*entries_)[slot(vertex)] = {.vertex = vertex, .generation = generation_, .corner = corner};
  }

private:
  // CR0-CR7 (rotation, translation) and OFX, OFY, H, as the control block lays them out.
  struct Inputs {
    std::array<std::uint64_t, 4> camera;
    std::array<std::uint32_t, 3> screen;
    std::uint32_t mode;
  };
  static_assert(gte::kTranslationZ - gte::kRotation + 1 == 8 && gte::kH - gte::kOfx + 1 == 3);
  static constexpr unsigned kSlotBits = 12;
  static constexpr std::size_t kSlots = std::size_t{1} << kSlotBits;
  struct Entry {
    std::uint64_t vertex;
    std::uint32_t generation;
    Corner corner;
  };
  [[nodiscard]] static std::size_t slot(std::uint64_t vertex) {
    return static_cast<std::size_t>((vertex * 0x9E3779B97F4A7C15ull) >> (64u - kSlotBits));
  }

  std::unique_ptr<std::array<Entry, kSlots>> entries_ = std::make_unique<std::array<Entry, kSlots>>();
  Inputs inputs_{};
  std::uint32_t generation_ = 1; // entries start at 0, matching none
};

} // namespace psx::cpu
