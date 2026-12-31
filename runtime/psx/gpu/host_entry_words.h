// host_entry_words.h — record entries a title's draw carries to the record as host GP0 words the device runs as NOPs
// (opcode 0): a header tagged in bits 16-23, then payload words tagged 0xA5 there. The record tap and the replay's
// packet decoder both turn them back into the entry.
#pragma once

#include "frame_record.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace psx::gpu {

class HostEntryWords {
public:
  // The words of the entry `header` starts, 0 when it starts none.
  [[nodiscard]] static std::size_t length(std::uint32_t header);
  [[nodiscard]] static bool continues(std::uint32_t word);
  // The entry `words` begin with under `state`, or nothing when they do not begin with a whole one.
  [[nodiscard]] static std::optional<present::RecordEntry> decode(std::span<const std::uint32_t> words,
                                                                  const present::RecordDrawState &state);

  // A header with the id's low half, then the id's high half and each camera float's two halves.
  static constexpr std::size_t kShadowSceneWords = 2 + 2 * present::SceneCamera::kFloats;
  [[nodiscard]] static std::array<std::uint32_t, kShadowSceneWords> shadowScene(const present::ShadowSceneRef &scene);

  // A header, then each float's two halves.
  static constexpr std::size_t kSurfaceSceneWords = 1 + 2 * present::SurfaceScene::kFloats;
  [[nodiscard]] static std::array<std::uint32_t, kSurfaceSceneWords> surfaceScene(const present::SurfaceScene &scene);
  // A header, then each float's two halves.
  static constexpr std::size_t kSurfacePolygonWords = 1 + 2 * present::SurfacePolygon::kFloats;
  [[nodiscard]] static std::array<std::uint32_t, kSurfacePolygonWords>
  surfacePolygon(const present::SurfacePolygon &polygon);
  // A header, then each float's two halves.
  static constexpr std::size_t kSkySceneWords = 1 + 2 * present::SkyScene::kFloats;
  [[nodiscard]] static std::array<std::uint32_t, kSkySceneWords> skyScene(const present::SkyScene &scene);
  // A header, then each float's two halves.
  static constexpr std::size_t kFlameShadeWords = 1 + 2 * present::FlameShade::kFloats;
  [[nodiscard]] static std::array<std::uint32_t, kFlameShadeWords> flameShade(const present::FlameShade &flame);
  // A header, then each float's two halves.
  static constexpr std::size_t kLavaShadeWords = 1 + 2 * present::LavaShade::kFloats;
  [[nodiscard]] static std::array<std::uint32_t, kLavaShadeWords> lavaShade(const present::LavaShade &lava);
  // A header, then each word's two halves.
  static constexpr std::size_t kCoverSceneWords = 1 + 2 * present::CoverScene::kWords;
  [[nodiscard]] static std::array<std::uint32_t, kCoverSceneWords> coverScene(const present::CoverScene &scene);
};

} // namespace psx::gpu
