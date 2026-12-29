// gte.h — one Core's GTE (COP2): its register file, the engine that runs it and the places of its projections.
#pragma once

#include "gte/gte_engine.h"
#include "gte/gte_op_log.h"
#include "gte/gte_projection_memo.h"
#include "gte_preop_observer.h"
#include "gte_registers.h"
#include "gte_state.h"
#include "projected_vertex.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

class Core;

namespace psx::cpu {

// `place`, at view depth `depth`, sorted `nearer` view units nearer than it lies: its depth less that, never below 0,
// and its nearer what its depth lost (GtePlace::nearer).
inline void placeNearer(GtePlace &place, float depth, float nearer) {
  place.z = std::max(depth - nearer, 0.0f);
  place.nearer = std::max(depth, 0.0f) - place.z;
}

class Gte {
public:
  explicit Gte(Core &core);
  Gte(const Gte &) = delete;
  Gte &operator=(const Gte &) = delete;
  Gte(Gte &&) = delete;
  Gte &operator=(Gte &&) = delete;
  ~Gte() = default;

  // Aborts on SXY0..SXYP: a projected vertex is read whole, place and all, through `projected`.
  std::uint32_t readData(std::uint32_t reg) {
    if (reg >= gte::kSxy0 && reg <= gte::kSxyP) [[unlikely]] {
      screenFifoRead(reg);
    }
    return engine_.readData(reg);
  }
  // A write to the SXY FIFO puts that entry on the pixel its word names.
  void writeData(std::uint32_t reg, std::uint32_t value) {
    engine_.writeData(reg, value);
    if (reg >= gte::kSxy0 && reg <= gte::kSxyP) [[unlikely]] {
      placeScreenWord(reg, value);
    }
  }
  // A guest move (MTC2, LWC2) of a placed word: an SXY entry takes `place` as noted, its depth unscaled by `projected`.
  void moveData(std::uint32_t reg, std::uint32_t value, const GtePlace &place);
  std::uint32_t readControl(std::uint32_t reg) {
    return engine_.readControl(reg);
  }
  void writeControl(std::uint32_t reg, std::uint32_t value);
  // One COP2 command at the Core's current PC, with the Core's GTE observer; under a ProjectionMemoScope, RTPS and
  // RTPT reuse corners projected before.
  void execute(std::uint32_t instruction);

  // The rotation matrix, CR0..CR4.
  void loadRotation(std::span<const std::uint32_t, gte::kRotationWords> words) {
    loadControl(gte::kRotation, words);
  }
  gte::RotationWords storeRotation() {
    return storeControl<gte::kRotationWords>(gte::kRotation);
  }
  // The light matrix, CR8..CR12, packed as the rotation is.
  void loadLight(std::span<const std::uint32_t, gte::kRotationWords> words) {
    loadControl(gte::kLight0, words);
  }
  gte::RotationWords storeLight() {
    return storeControl<gte::kRotationWords>(gte::kLight0);
  }
  // The translation vector, CR5..CR7.
  void loadTranslation(const gte::TranslationWords &words) {
    loadControl(gte::kTranslationX, words);
  }

  // SXY entry 0..2 with its place: from the projection that pushed it, as noted for a placed word a guest moved in, or
  // its word's pixel once any other write replaced it.
  // Its depth is in the title's common view units: SZ times the open DepthUnit's scale less its nearer, and times the
  // carried translation's scale less its nearer, 0 when that is not in front of the eye; its `back` gains the carried
  // translation's slot and it takes that translation's model.
  gte::ProjectedVertex projected(std::uint32_t entry) {
    if (entry >= std::size(regs_.places)) {
      noScreenEntry(entry);
    }
    GtePlace place = regs_.places[entry];
    if (place.site != 0) {
      return {engine_.readData(gte::kSxy0 + entry), place};
    }
    float scale = depthScale_;
    float nearer = depthNearer_;
    if (const GteTranslationDepth &translation = regs_.translationDepth; translation.carried != 0) {
      scale *= translation.scale;
      nearer += translation.nearer;
      place.back += translation.slot;
      place.model = translation.model;
    } else if (depthModel_ != 0) {
      place.model = depthModel_;
    }
    placeNearer(place, place.z * scale, nearer);
    return {engine_.readData(gte::kSxy0 + entry), place};
  }
  // The guest loaded TRZ from a word carrying `depth` (carried 0: from an untagged one). A host write of TRZ drops it.
  void carryTranslation(const GteTranslationDepth &depth) {
    regs_.translationDepth = depth;
  }

  // Projections from now on place their vertices at the view position RTPS truncates to whole units.
  void setExactPlaces(bool exact) {
    regs_.exactPlaces = exact ? 1u : 0u;
  }

  // A host draw's steps over its own values, without the guest's observer; each leaves the registers it runs through
  // changed, so the caller saves the GTE around them (saveRaw).
  struct Corner {
    gte::ProjectedVertex vertex;
    std::uint16_t depth;     // SZ3
    std::uint32_t flags;     // FLAG as RTPT's corner 0 or 1
    std::uint32_t lastFlags; // FLAG as its corner 2, depth cue included
  };
  // `point` projected as an RTPT corner under the loaded matrices.
  Corner projectCorner(const std::array<std::int16_t, 3> &point) {
    const GteEngine::Corner corner = engine_.projectCorner(point);
    return {projected(2), corner.depth, corner.flags, corner.lastFlags};
  }
  [[nodiscard]] static constexpr bool failed(std::uint32_t flags) {
    return GteEngine::failed(flags);
  }
  // MAC0 as NCLIP leaves it.
  [[nodiscard]] static std::int32_t normalClip(std::uint32_t sxy0, std::uint32_t sxy1, std::uint32_t sxy2) {
    return static_cast<std::int32_t>(GteEngine::normalClipSum(sxy0, sxy1, sxy2));
  }
  // OTZ as AVSZ3 leaves it for SZ1..SZ3 `depths`.
  std::uint16_t averageDepth3(const std::array<std::uint16_t, 3> &depths) {
    for (std::uint32_t i = 0; i != 3u; ++i) {
      engine_.writeData(gte::kSz1 + i, depths[i]);
    }
    engine_.execute(gte::kAvsz3);
    return static_cast<std::uint16_t>(engine_.readData(gte::kOtz));
  }
  // RGB2 as DPCS leaves it for `rgb` at IR0 `intensity`.
  std::uint32_t depthCued(std::uint32_t rgb, std::int32_t intensity) {
    engine_.writeData(gte::kIr0, static_cast<std::uint32_t>(intensity));
    engine_.writeData(gte::kRgbc, rgb);
    engine_.execute(gte::kDpcs);
    return engine_.readData(gte::kRgb2);
  }

  // The whole register file, flags and SXY places, copied without running a read port.
  GteRawState saveRaw() const;
  void restoreRaw(const GteRawState &state);

  GteRegs &registers() {
    return regs_;
  }
  const GteRegs &registers() const {
    return regs_;
  }
  // The explicitly armed observer around each guest GTE command.
  GtePreOpObserver &observer() {
    return observer_;
  }

private:
  [[noreturn]] [[gnu::cold]] static void screenFifoRead(std::uint32_t reg);
  [[noreturn]] [[gnu::cold]] static void noScreenEntry(std::uint32_t entry);
  // The place of an SXY entry a word was written to: that word's pixel.
  void placeScreenWord(std::uint32_t reg, std::uint32_t value);
  void loadControl(std::uint32_t first, std::span<const std::uint32_t> words) {
    for (std::uint32_t i = 0; i < words.size(); ++i) {
      writeControl(first + i, words[i]);
    }
  }
  template <std::size_t Count> std::array<std::uint32_t, Count> storeControl(std::uint32_t first) {
    std::array<std::uint32_t, Count> words{};
    for (std::uint32_t i = 0; i < Count; ++i) {
      words[i] = readControl(first + i);
    }
    return words;
  }

  friend class DepthUnit;
  friend class ProjectionMemoScope;

  Core &core_;
  GteRegs regs_{};
  GteEngine engine_{regs_};
  GteOpLog opLog_;
  GtePreOpObserver observer_;
  float depthScale_ = 1.0f;
  float depthNearer_ = 0.0f;
  std::uint32_t depthModel_ = 0;
  std::unique_ptr<ProjectionMemo> memo_;
  ProjectionMemo *openMemo_ = nullptr;
};

// While open, RTPS and RTPT take a corner already projected under the same registers from the GTE's memo, bit for bit:
// a loop whose records share vertices opens one around itself.
class ProjectionMemoScope {
public:
  explicit ProjectionMemoScope(Gte &gte) : gte_(gte), previous_(gte.openMemo_) {
    if (!gte_.memo_) {
      gte_.memo_ = std::make_unique<ProjectionMemo>();
    }
    gte_.openMemo_ = gte_.memo_.get();
  }
  ProjectionMemoScope(const ProjectionMemoScope &) = delete;
  ProjectionMemoScope &operator=(const ProjectionMemoScope &) = delete;
  ProjectionMemoScope(ProjectionMemoScope &&) = delete;
  ProjectionMemoScope &operator=(ProjectionMemoScope &&) = delete;
  ~ProjectionMemoScope() {
    gte_.openMemo_ = previous_;
  }

private:
  Gte &gte_;
  ProjectionMemo *previous_;
};

// While open, `projected` depths are SZ times `scale`, less `nearer`: a draw site whose translation and model are
// scaled from the title's common view units (a moby drawn at its own position shift) names that scale, so depths
// compare across draws, and one the guest sorts nearer than it lies (a bias in ordering-table bins) names that
// distance. With `model`, corners whose translation names none belong to that model.
class DepthUnit {
public:
  DepthUnit(Gte &gte, float scale, float nearer = 0.0f, std::uint32_t model = 0)
      : gte_(gte), previousScale_(gte.depthScale_), previousNearer_(gte.depthNearer_), previousModel_(gte.depthModel_) {
    gte_.depthScale_ = scale;
    gte_.depthNearer_ = nearer;
    gte_.depthModel_ = model;
  }
  DepthUnit(const DepthUnit &) = delete;
  DepthUnit &operator=(const DepthUnit &) = delete;
  DepthUnit(DepthUnit &&) = delete;
  DepthUnit &operator=(DepthUnit &&) = delete;
  ~DepthUnit() {
    gte_.depthScale_ = previousScale_;
    gte_.depthNearer_ = previousNearer_;
    gte_.depthModel_ = previousModel_;
  }

private:
  Gte &gte_;
  float previousScale_;
  float previousNearer_;
  std::uint32_t previousModel_;
};

} // namespace psx::cpu
