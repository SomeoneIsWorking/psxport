#include "gte.h"

#include "core.h"
#include "render_substrate.h"

#include <lucent/log.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace psx::cpu {

namespace {

inline constexpr std::uint32_t kOpMask = 0x3F;
inline constexpr std::uint32_t kOpRtps = 0x01;
inline constexpr std::uint32_t kOpRtpt = 0x30;
bool isScreenFifo(std::uint32_t reg) {
  return reg >= gte::kSxy0 && reg <= gte::kSxyP;
}

} // namespace

Gte::Gte(Core &core) : core_(core) {}

std::uint32_t Gte::readData(std::uint32_t reg) {
  if (isScreenFifo(reg)) {
    lucent::error("gte", "data register {} read as a word; a projected vertex is read through Gte::projected", reg);
    std::abort();
  }
  return engine_.readData(reg);
}

void Gte::writeData(std::uint32_t reg, std::uint32_t value) {
  engine_.writeData(reg, value);
  if (!isScreenFifo(reg)) {
    return;
  }
  const GtePlace place = gte::ProjectedVertex::whole(value).place();
  if (reg == gte::kSxyP) {
    regs_.places[0] = regs_.places[1];
    regs_.places[1] = regs_.places[2];
    regs_.places[2] = place;
  } else {
    regs_.places[reg - gte::kSxy0] = place;
  }
}

void Gte::moveData(std::uint32_t reg, std::uint32_t value, const GtePlace &place) {
  writeData(reg, value);
  if (isScreenFifo(reg)) {
    regs_.places[std::min(reg, gte::kSxy2) - gte::kSxy0] = place;
  }
}

gte::ProjectedVertex Gte::projected(std::uint32_t entry) {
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
  }
  const float depth = place.z * scale;
  place.z = std::max(depth - nearer, 0.0f);
  place.nearer = std::max(depth, 0.0f) - place.z;
  return {engine_.readData(gte::kSxy0 + entry), place};
}

std::uint32_t Gte::readControl(std::uint32_t reg) {
  return engine_.readControl(reg);
}

void Gte::writeControl(std::uint32_t reg, std::uint32_t value) {
  engine_.writeControl(reg, value);
  if (reg == gte::kTranslationZ) {
    regs_.translationDepth = {};
  }
}

void Gte::execute(std::uint32_t instruction) {
  observer_.observeAround(&core_, core_.pc, instruction, [this, instruction] {
    if (!opLog_.enabled()) {
      engine_.execute(instruction);
      return;
    }
    const GteRegs before = regs_;
    engine_.execute(instruction);
    opLog_.record(instruction, before, regs_);
  });
  const std::uint32_t op = instruction & kOpMask;
  if (op != kOpRtps && op != kOpRtpt) {
    return;
  }
  core_.rsub.otAttr.trackGte(&core_);
}

GteRawState Gte::saveRaw() const {
  GteRawState state{};
  std::memcpy(state.reg, regs_.REG, sizeof state.reg);
  state.flags = regs_.FLAGS;
  std::memcpy(state.places, regs_.places, sizeof state.places);
  state.translationDepth = regs_.translationDepth;
  return state;
}

void Gte::restoreRaw(const GteRawState &state) {
  std::memcpy(regs_.REG, state.reg, sizeof state.reg);
  regs_.FLAGS = state.flags;
  std::memcpy(regs_.places, state.places, sizeof regs_.places);
  regs_.translationDepth = state.translationDepth;
}

} // namespace psx::cpu
