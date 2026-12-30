// record_shadow_map.h — a shadow scene's casters drawn into a map from its light, and the uniform record.frag shades
// kOpShadow triangles against it with (present::ShadowScene, RecordRasterPlan::shadow).
//
// The map looks along the light's view axis with parallel rays: a texel is a fixed stretch of the world across the
// light, on a grid that stays put as the light's camera moves. Two cascades share the texture, one above the other: the
// far one spans ShadowLight::reach either side of the camera's axis, the near one a fixed 2560 world units either side.
// Each texel holds the nearest caster's depth along the axis, kNoCaster where none stands. Placed meshes stay in one
// storage buffer while a scene holds them, and placements that follow each other with one transform are one indirect
// draw; a light draw's casters follow them for the scene.
#pragma once

#include "gpu_work.h"
#include "render_device.h"
#include "shadow_scene.h"

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace psx::render {

// record.frag's Params shadow fields.
struct ShadowUniform {
  std::array<float, 4> view{};                // focal, centre (VRAM), strength
  std::array<std::array<float, 4>, 3> rows{}; // the light's view position of a view position: rows . view + w
  std::array<float, 4> map{};  // the near cascade's origin across the light, texels a world unit, ShadowLight::behind
  std::array<float, 4> far{};  // the far cascade's, the far half's first row
  std::array<float, 4> bias{}; // a share of depth, texels of slope, the light's grazing, the least share
};

class RecordShadowMap {
public:
  explicit RecordShadowMap(RenderDevice &device);
  ~RecordShadowMap();
  RecordShadowMap(const RecordShadowMap &) = delete;
  RecordShadowMap &operator=(const RecordShadowMap &) = delete;
  RecordShadowMap(RecordShadowMap &&) = delete;
  RecordShadowMap &operator=(RecordShadowMap &&) = delete;

  // `scene`'s casters drawn into the map in `cmd`, unless it is the scene drawn last; the work counted into `work`.
  void draw(SDL_GPUCommandBuffer *cmd, const std::shared_ptr<const present::ShadowScene> &scene, GpuWork &work);
  [[nodiscard]] SDL_GPUTexture *texture() const {
    return map_;
  }
  // The uniform for triangles drawn through `view` shading against `scene`'s light.
  [[nodiscard]] static ShadowUniform uniform(const present::SceneCamera &view, const present::ShadowLight &light);

private:
  // A mesh's corners in the buffer.
  struct Resident {
    std::weak_ptr<const present::ShadowMesh> mesh;
    std::uint32_t first = 0;
    std::uint32_t count = 0;
  };
  struct Corner {
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
    float unused = 0.0F;
  };
  // Placements with one transform, as a stretch of the indirect draws.
  struct Group {
    std::array<std::array<float, 4>, 3> rows{}; // the light's view position of a corner
    std::uint32_t first = 0;
    std::uint32_t count = 0;
  };
  // The scene's draws, its light-draw casters from corner `casters`; and their upload.
  void group(const present::ShadowScene &scene, std::uint32_t casters);
  void uploadRuns(SDL_GPUCommandBuffer *cmd, GpuWork &work);
  // The scene's meshes resident and its light-draw casters after them; the corner those start at.
  std::uint32_t upload(SDL_GPUCommandBuffer *cmd, const present::ShadowScene &scene, GpuWork &work);
  [[nodiscard]] bool resident(const present::ShadowMesh *mesh) const;

  RenderDevice &device_;
  SDL_GPUGraphicsPipeline *pipeline_ = nullptr;
  SDL_GPUTexture *map_ = nullptr;
  SDL_GPUTexture *depth_ = nullptr;
  SDL_GPUBuffer *corners_ = nullptr;
  std::uint32_t capacity_ = 0; // corners
  std::uint32_t residentEnd_ = 0;
  std::unordered_map<const present::ShadowMesh *, Resident> residents_;
  std::vector<Corner> staged_;
  SDL_GPUTransferBuffer *upload_ = nullptr;
  std::uint32_t uploadBytes_ = 0;
  std::vector<Group> groups_;
  std::vector<SDL_GPUIndirectDrawCommand> runs_;
  SDL_GPUBuffer *runBuffer_ = nullptr;
  SDL_GPUTransferBuffer *runUpload_ = nullptr;
  std::uint32_t runBytes_ = 0;
  std::weak_ptr<const present::ShadowScene> drawn_;
};

} // namespace psx::render
