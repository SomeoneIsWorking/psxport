// host_entry_words.cpp — HostEntryWords. See host_entry_words.h.
#include "host_entry_words.h"

#include "sky_shade_words.h"

#include <algorithm>
#include <bit>
#include <type_traits>

namespace psx::gpu {
namespace {

constexpr std::uint32_t kTagMask = 0xFFFF0000u;
constexpr std::uint32_t kShadowSceneTag = 0x005C0000u;
constexpr std::uint32_t kSurfaceSceneTag = 0x005D0000u;
constexpr std::uint32_t kSurfacePolygonTag = 0x005E0000u;
constexpr std::uint32_t kSkySceneTag = 0x005F0000u;
constexpr std::uint32_t kPayloadTag = 0x00A50000u;
constexpr std::uint32_t kHalf = 0xFFFFu;

} // namespace

std::size_t HostEntryWords::length(std::uint32_t header) {
  if (SkyShadeWords::startsGp0(header)) {
    return SkyShadeWords::kGp0Words;
  }
  switch (header & kTagMask) {
  case kShadowSceneTag:
    return kShadowSceneWords;
  case kSurfaceSceneTag:
    return kSurfaceSceneWords;
  case kSurfacePolygonTag:
    return kSurfacePolygonWords;
  case kSkySceneTag:
    return kSkySceneWords;
  default:
    return 0;
  }
}

bool HostEntryWords::continues(std::uint32_t word) {
  return (word & kTagMask) == kPayloadTag;
}

std::optional<present::RecordEntry> HostEntryWords::decode(std::span<const std::uint32_t> words,
                                                           const present::RecordDrawState &state) {
  if (words.empty()) {
    return std::nullopt;
  }
  if (SkyShadeWords::startsGp0(words[0])) {
    if (const std::optional<present::SkyShade> shade = SkyShadeWords::fromGp0(words)) {
      return present::RecordEntry{*shade};
    }
    return std::nullopt;
  }
  const std::size_t length = HostEntryWords::length(words[0]);
  if (length == 0 || words.size() < length || !std::all_of(words.begin() + 1, words.begin() + length, continues)) {
    return std::nullopt;
  }
  // The float whose halves are the payload words `low` and `low + 1`.
  const auto floatAt = [&words](std::size_t low) {
    return std::bit_cast<float>((words[low] & kHalf) | ((words[low + 1] & kHalf) << 16u));
  };
  // The entry whose floats' halves follow the header.
  const auto entryOf = [&floatAt]<typename T>(std::type_identity<T>) {
    std::array<float, T::kFloats> floats{};
    for (std::size_t i = 0; i < floats.size(); ++i) {
      floats.at(i) = floatAt(1 + 2 * i);
    }
    return T::fromFloats(floats);
  };
  if ((words[0] & kTagMask) == kSurfacePolygonTag) {
    return present::RecordEntry{entryOf(std::type_identity<present::SurfacePolygon>{})};
  }
  if ((words[0] & kTagMask) == kSkySceneTag) {
    return present::RecordEntry{entryOf(std::type_identity<present::SkyScene>{})};
  }
  if ((words[0] & kTagMask) == kSurfaceSceneTag) {
    present::SurfaceScene scene = entryOf(std::type_identity<present::SurfaceScene>{});
    scene.view.centreX += static_cast<float>(state.offsetX);
    scene.view.centreY += static_cast<float>(state.offsetY);
    return present::RecordEntry{scene};
  }
  if ((words[0] & kTagMask) != kShadowSceneTag || words.size() < kShadowSceneWords ||
      !std::all_of(words.begin() + 1, words.begin() + kShadowSceneWords, continues)) {
    return std::nullopt;
  }
  std::array<float, present::SceneCamera::kFloats> floats{};
  for (std::size_t i = 0; i < floats.size(); ++i) {
    floats.at(i) = std::bit_cast<float>((words[2 + 2 * i] & kHalf) | ((words[3 + 2 * i] & kHalf) << 16u));
  }
  present::ShadowSceneRef scene{.id = (words[0] & kHalf) | ((words[1] & kHalf) << 16u),
                                .view = present::SceneCamera::fromFloats(floats)};
  scene.view.centreX += static_cast<float>(state.offsetX);
  scene.view.centreY += static_cast<float>(state.offsetY);
  return present::RecordEntry{scene};
}

std::array<std::uint32_t, HostEntryWords::kShadowSceneWords>
HostEntryWords::shadowScene(const present::ShadowSceneRef &scene) {
  std::array<std::uint32_t, kShadowSceneWords> words{kShadowSceneTag | (scene.id & kHalf),
                                                     kPayloadTag | (scene.id >> 16u)};
  const std::array<float, present::SceneCamera::kFloats> floats = scene.view.floats();
  for (std::size_t i = 0; i < floats.size(); ++i) {
    const auto bits = std::bit_cast<std::uint32_t>(floats.at(i));
    words.at(2 + 2 * i) = kPayloadTag | (bits & kHalf);
    words.at(3 + 2 * i) = kPayloadTag | (bits >> 16u);
  }
  return words;
}

namespace {

// `tag`, then each of `floats`' two halves.
template <std::size_t Floats>
std::array<std::uint32_t, 1 + 2 * Floats> floatWords(std::uint32_t tag, const std::array<float, Floats> &floats) {
  std::array<std::uint32_t, 1 + 2 * Floats> words{tag};
  for (std::size_t i = 0; i < floats.size(); ++i) {
    const auto bits = std::bit_cast<std::uint32_t>(floats.at(i));
    words.at(1 + 2 * i) = kPayloadTag | (bits & kHalf);
    words.at(2 + 2 * i) = kPayloadTag | (bits >> 16u);
  }
  return words;
}

} // namespace

std::array<std::uint32_t, HostEntryWords::kSurfaceSceneWords>
HostEntryWords::surfaceScene(const present::SurfaceScene &scene) {
  return floatWords(kSurfaceSceneTag, scene.floats());
}

std::array<std::uint32_t, HostEntryWords::kSurfacePolygonWords>
HostEntryWords::surfacePolygon(const present::SurfacePolygon &polygon) {
  return floatWords(kSurfacePolygonTag, polygon.floats());
}

std::array<std::uint32_t, HostEntryWords::kSkySceneWords> HostEntryWords::skyScene(const present::SkyScene &scene) {
  return floatWords(kSkySceneTag, scene.floats());
}

} // namespace psx::gpu
