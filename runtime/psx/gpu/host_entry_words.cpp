// host_entry_words.cpp — HostEntryWords. See host_entry_words.h.
#include "host_entry_words.h"

#include "sky_shade_words.h"

#include <algorithm>
#include <bit>

namespace psx::gpu {
namespace {

constexpr std::uint32_t kTagMask = 0xFFFF0000u;
constexpr std::uint32_t kShadowSceneTag = 0x005C0000u;
constexpr std::uint32_t kPayloadTag = 0x00A50000u;
constexpr std::uint32_t kHalf = 0xFFFFu;

} // namespace

std::size_t HostEntryWords::length(std::uint32_t header) {
  if (SkyShadeWords::startsGp0(header)) {
    return SkyShadeWords::kGp0Words;
  }
  return (header & kTagMask) == kShadowSceneTag ? kShadowSceneWords : 0;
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

} // namespace psx::gpu
