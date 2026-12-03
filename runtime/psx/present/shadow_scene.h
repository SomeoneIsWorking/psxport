// shadow_scene.h — what a present's shadows are cast from: a camera at the light and the polygons the title's draw
// section drew through it (ShadowAim, ReplayFrame).
//
// A title that casts shadows aims each run of its draw section at the light: inside a GuestRedraw it writes the
// camera inputs its draw reads so the section draws from the light, and names that camera. The section's own culls
// then keep what the light sees. Its opaque polygons with view depth are the casters, kept at their places on the
// light's screen. The scene is stored here under an id the title's real draw names in its record with the camera it
// draws through (ShadowSceneRef), so the real frame and each in-between shade against their own.
#pragma once

#include "frame_record.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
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
};

// A triangle on the light's screen: drawing-coordinate places and view depth from the light.
struct ShadowCaster {
  std::array<float, 3> x{};
  std::array<float, 3> y{};
  std::array<float, 3> z{};
};

struct ShadowScene {
  ShadowLight light;
  std::vector<ShadowCaster> casters;
};

// The title's aim at the light.
class ShadowAim {
public:
  virtual ~ShadowAim() = default;
  // Inside `redraw`, the section's inputs already written for the moment it draws: writes the camera inputs that make
  // the section draw from the light and names that light; nothing when this moment casts no shadows.
  [[nodiscard]] virtual std::optional<ShadowLight> aim(Core &core, GuestRedraw &redraw) const = 0;
};

class ShadowScenes {
public:
  // Scenes older than this many are dropped; a record naming one shades nothing.
  static constexpr std::size_t kKept = 16;

  // `scene` stored, its id (never 0).
  std::uint32_t add(ShadowScene scene);
  [[nodiscard]] std::shared_ptr<const ShadowScene> find(std::uint32_t id) const;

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
  struct Stored {
    std::uint32_t id = 0;
    std::shared_ptr<const ShadowScene> scene;
  };
  std::array<Stored, kKept> stored_{};
  std::uint32_t next_ = 1;
  std::optional<std::uint32_t> current_;
  bool lighting_ = false;
};

// The casters among `entries`, a decoded draw from the light: each opaque polygon whose vertices all have view depth,
// a quad as two triangles.
std::vector<ShadowCaster> shadowCasters(std::span<const RecordEntry> entries);

} // namespace psx::present
