// sky_shade_words.cpp — SkyShadeWords. See sky_shade_words.h.
#include "sky_shade_words.h"

#include <bit>

namespace psx::gpu {
namespace {

constexpr std::uint32_t kTagMask = 0xFFFF0000u;
constexpr std::uint32_t kHeaderTag = 0x005B0000u;
constexpr std::uint32_t kPayloadTag = 0x00A50000u;
constexpr std::uint32_t kHalf = 0xFFFFu;

} // namespace

RecordOp SkyShadeWords::op(const present::SkyShade &shade) {
  RecordOp op{};
  const auto put = [&op](std::size_t at, std::span<const float> values) {
    for (std::size_t i = 0; i < values.size(); ++i) {
      op.at(at + i) = std::bit_cast<std::uint32_t>(values[i]);
    }
  };
  put(kSkyView, shade.view);
  put(kSkyFocal, std::array{shade.focal, shade.centreX, shade.centreY});
  put(kSkyEye, shade.eye);
  put(kSkySun, shade.sun);
  put(kSkyTime, std::array{shade.time});
  op[kSkyHorizon] = shade.horizon;
  op[kSkyZenith] = shade.zenith;
  op[kSkySunColour] = shade.sunColour;
  put(kSkyZenithElevation,
      std::array{shade.zenithElevation, shade.cloudBase, shade.cloudTop, shade.cloudScale, shade.cloudCover});
  return op;
}

present::SkyShade SkyShadeWords::fromOp(const RecordOp &op, std::uint32_t polygons) {
  const auto at = [&op](std::size_t i) {
    return std::bit_cast<float>(op.at(i));
  };
  present::SkyShade shade;
  for (std::size_t i = 0; i < shade.view.size(); ++i) {
    shade.view.at(i) = at(kSkyView + i);
  }
  shade.focal = at(kSkyFocal);
  shade.centreX = at(kSkyCentreX);
  shade.centreY = at(kSkyCentreY);
  for (std::size_t i = 0; i < 3; ++i) {
    shade.eye.at(i) = at(kSkyEye + i);
    shade.sun.at(i) = at(kSkySun + i);
  }
  shade.time = at(kSkyTime);
  shade.horizon = op[kSkyHorizon];
  shade.zenith = op[kSkyZenith];
  shade.sunColour = op[kSkySunColour];
  shade.zenithElevation = at(kSkyZenithElevation);
  shade.cloudBase = at(kSkyCloudBase);
  shade.cloudTop = at(kSkyCloudTop);
  shade.cloudScale = at(kSkyCloudScale);
  shade.cloudCover = at(kSkyCloudCover);
  shade.polygons = polygons;
  return shade;
}

std::array<std::uint32_t, SkyShadeWords::kGp0Words> SkyShadeWords::gp0(const present::SkyShade &shade) {
  std::array<std::uint32_t, kGp0Words> words{};
  words[0] = kHeaderTag | (shade.polygons & kHalf);
  const RecordOp words32 = op(shade);
  for (std::size_t i = 1; i < words32.size(); ++i) {
    words.at(2 * i - 1) = kPayloadTag | (words32[i] & kHalf);
    words.at(2 * i) = kPayloadTag | (words32[i] >> 16u);
  }
  return words;
}

bool SkyShadeWords::startsGp0(std::uint32_t word) {
  return (word & kTagMask) == kHeaderTag;
}

bool SkyShadeWords::continuesGp0(std::uint32_t word) {
  return (word & kTagMask) == kPayloadTag;
}

std::optional<present::SkyShade> SkyShadeWords::fromGp0(std::span<const std::uint32_t> words) {
  if (words.size() < kGp0Words || !startsGp0(words[0])) {
    return std::nullopt;
  }
  RecordOp words32{};
  for (std::size_t i = 1; i < words32.size(); ++i) {
    const std::uint32_t low = words[2 * i - 1];
    const std::uint32_t high = words[2 * i];
    if (!continuesGp0(low) || !continuesGp0(high)) {
      return std::nullopt;
    }
    words32.at(i) = (low & kHalf) | ((high & kHalf) << 16u);
  }
  return fromOp(words32, words[0] & kHalf);
}

} // namespace psx::gpu
