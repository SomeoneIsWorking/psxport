// gte_control.h — the GTE control registers a render runs a body under: read at save time, blended between two
// saved states, written for the render and handed back.
#pragma once

#include "blend.h"
#include "gte.h"
#include "gte_registers.h"

#include <lucent/rotation.h>

#include <array>
#include <cstdint>

namespace psx::present {

inline constexpr std::uint32_t kGteControlRegisters = 32;

using GteControl = std::array<std::uint32_t, kGteControlRegisters>;

// `gte`'s control registers, without clearing its flags.
GteControl readGteControl(const psx::cpu::Gte &gte);
// Writes every control register but the flags.
void writeGteControl(psx::cpu::Gte &gte, const GteControl &control);
// The rotation the GTE's 4.12 matrix words hold.
lucent::rotation::Matrix3 rotationMatrix(const gte::RotationWords &words);
// A rotation matrix `t` of the way from `from` to `to`: its turn along the shorter arc, its stretch blended.
gte::RotationWords rotationBetween(const gte::RotationWords &from, const gte::RotationWords &to, float t);
// A rotation whose rows carry a scale (a widened axis, a shake) `t` of the way: the unscaled turn along the shorter
// arc, then scaled by `to`'s rows.
gte::RotationWords scaledRowsBetween(const gte::RotationWords &from, const gte::RotationWords &to, float t);
// A world-to-view MATRIX: its rotation and the translation -R*C that puts the camera C at the origin.
struct ViewTransform {
  gte::RotationWords rotation{};
  gte::TranslationWords translation{};
};
// The translation of a view `t` of the way, under its blended rotation `shown`: the camera moves straight, so an
// object that moves with the camera holds its place on screen, which a straight translation does not while it turns.
gte::TranslationWords
viewTranslationBetween(const ViewTransform &from, const ViewTransform &to, const gte::RotationWords &shown, float t);
// The control registers `t` of the way from `from` to `to`: rotation turns and translation moves, every
// other register is `to`'s.
GteControl blendGteControl(const GteControl &from, const GteControl &to, float t);

// The whole GTE as a render found it, handed back when the render is done.
class GteGuard {
public:
  explicit GteGuard(psx::cpu::Gte &gte);
  ~GteGuard();
  GteGuard(const GteGuard &) = delete;
  GteGuard &operator=(const GteGuard &) = delete;
  GteGuard(GteGuard &&) = delete;
  GteGuard &operator=(GteGuard &&) = delete;

private:
  psx::cpu::Gte &gte_;
  GteRawState saved_;
};

} // namespace psx::present
