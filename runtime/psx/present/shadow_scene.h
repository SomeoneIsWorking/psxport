// shadow_scene.h — what a present's shadows are cast from: a camera at the light and the casters it sees (ShadowAim,
// ReplayFrame).
//
// A title names the light before each run of its draw section and either places meshes in the scene (the world it
// knows, and what its draw dispatches, at their matrices) or aims a second run of the section at the light, whose
// opaque polygons with view depth are the casters. The scene is stored here under an id the title's real draw names in
// its record with the camera it draws through (ShadowSceneRef), so the real frame and each in-between shade against
// their own.
#pragma once

#include "frame_record.h"
#include "scene_ring.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

class Core;

namespace psx::present {

class GuestRedraw;

// The light a title casts shadows from: a camera looking along it at what the picture shows. Its rotation stays fixed
// while the light's direction does: the map is drawn along that rotation's view axis, a sun's parallel rays, so where
// the camera stands along the axis only picks which casters the draw keeps.
struct ShadowLight {
  SceneCamera camera;    // its centre in drawing coordinates, as the casters' places
  float strength = 0.0F; // how much of a lit colour a shadowed pixel loses, 0 to 1
  float reach = 0.0F;    // half the map's width across the light, in world units, about the camera's axis
  // The slope from the light (depth over way across) at which a surface takes no more of a shadow, as it takes no more
  // of the light, from full at half of it; 0: every surface takes shadows in full.
  float grazing = 0.0F;
  float behind = 0.0F; // how far behind the camera casters and receivers still count, in world units
};

// A triangle on the light's screen: drawing-coordinate places and view depth from the light.
struct ShadowCaster {
  std::array<float, 3> x{};
  std::array<float, 3> y{};
  std::array<float, 3> z{};
};

// A caster's shape: triangles, three corners each, in its own space. Shared by every placement of it; the renderer
// keeps it on the GPU while any scene holds it.
struct ShadowMesh {
  std::vector<std::array<float, 3>> corners;
};

// A mesh in the world: world = rotation * corner + translation, the rotation row-major.
struct ShadowPlacement {
  std::shared_ptr<const ShadowMesh> mesh;
  std::array<float, 9> rotation{};
  std::array<float, 3> translation{};
};

struct ShadowScene {
  ShadowLight light;
  std::vector<ShadowCaster> casters;
  std::vector<ShadowPlacement> placed;
};

// The title's aim at the light.
class ShadowAim {
public:
  virtual ~ShadowAim() = default;
  // The scene the draw about to run casts into: its light and what stands still, the draw placing what it dispatches
  // (ShadowScenes::place). Reads guest state and runs no guest code; nothing when the title aims a light draw instead.
  [[nodiscard]] virtual std::optional<ShadowScene> scene(Core &core) = 0;
  // Inside `redraw`, the section's inputs already written for the moment it draws: writes the camera inputs that make
  // the section draw from the light and names that light; nothing when this moment casts no shadows.
  [[nodiscard]] virtual std::optional<ShadowLight> aim(Core &core, GuestRedraw &redraw) const = 0;
};

class ShadowScenes {
public:
  // Scenes older than this many are dropped; a record naming one shades nothing.
  static constexpr std::size_t kKept = 16;

  // `scene` stored, its id (never 0).
  std::uint32_t add(ShadowScene scene) {
    return ring_.add(std::make_shared<ShadowScene>(std::move(scene)));
  }
  [[nodiscard]] std::shared_ptr<const ShadowScene> find(std::uint32_t id) const {
    return ring_.find(id);
  }

  // `placement` added to the current scene, cast from as the draw about to run shades against it; nothing without one.
  void place(ShadowPlacement placement);

  // The scene the draw about to run shades against, which the title's draw names in its record.
  void setCurrent(std::optional<std::uint32_t> id) {
    current_ = id;
  }
  [[nodiscard]] std::optional<std::uint32_t> current() const {
    return current_;
  }

  // While the section draws from the light: a title's host producers that light or shade the picture (sky, sea)
  // stay out of it.
  class Lighting {
  public:
    explicit Lighting(ShadowScenes &scenes) : scenes_(scenes) {
      scenes_.lighting_ = true;
    }
    ~Lighting() {
      scenes_.lighting_ = false;
    }
    Lighting(const Lighting &) = delete;
    Lighting &operator=(const Lighting &) = delete;
    Lighting(Lighting &&) = delete;
    Lighting &operator=(Lighting &&) = delete;

  private:
    ShadowScenes &scenes_;
  };
  [[nodiscard]] bool lighting() const {
    return lighting_;
  }

private:
  SceneRing<ShadowScene, kKept> ring_;
  std::optional<std::uint32_t> current_;
  bool lighting_ = false;
};

// The casters among `entries`, a decoded draw from the light: each opaque polygon whose vertices all have view depth,
// a quad as two triangles.
std::vector<ShadowCaster> shadowCasters(std::span<const RecordEntry> entries);

} // namespace psx::present
