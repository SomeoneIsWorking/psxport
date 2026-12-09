// scene_ring.h — the last few scenes a title's draws stored, each under an id its record names (ShadowScenes,
// CoverViews): a present built on the render thread copies the ring and finds a record's scene there.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace psx::present {

template <typename Scene, std::size_t Kept> class SceneRing {
public:
  // `scene` stored, its id (never 0); the scene stored Kept ids before is dropped.
  std::uint32_t add(std::shared_ptr<Scene> scene) {
    const std::uint32_t id = next_++;
    if (next_ == 0) {
      next_ = 1;
    }
    stored_.at(id % Kept) = {.id = id, .scene = std::move(scene)};
    return id;
  }
  // The scene `id` names, null once dropped.
  [[nodiscard]] std::shared_ptr<const Scene> find(std::uint32_t id) const {
    const Stored &stored = stored_.at(id % Kept);
    return stored.id == id ? stored.scene : nullptr;
  }
  // The stored scene `id` names to change in place, null once dropped. A copy of the ring (a present build) may still
  // read it, so it is copied first when shared.
  [[nodiscard]] Scene *edit(std::uint32_t id) {
    Stored &stored = stored_.at(id % Kept);
    if (stored.id != id) {
      return nullptr;
    }
    if (stored.scene.use_count() > 1) {
      stored.scene = std::make_shared<Scene>(*stored.scene);
    }
    return stored.scene.get();
  }

private:
  struct Stored {
    std::uint32_t id = 0;
    std::shared_ptr<Scene> scene;
  };
  std::array<Stored, Kept> stored_{};
  std::uint32_t next_ = 1;
};

} // namespace psx::present
