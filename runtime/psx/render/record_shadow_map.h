// record_shadow_map.h — a shadow scene's casters drawn into a map from its light, and the uniform record.frag shades
// kOpShadow triangles against it with (present::ShadowScene, RecordRasterPlan::shadow).
//
// The map looks along the light's view axis with parallel rays: a texel is a fixed stretch of the world across the
// light (ShadowLight::reach over the map's width), on a grid that stays put as the light's camera moves. Each texel
// holds the nearest caster's depth along the axis, kNoCaster where none stands.
#pragma once

#include "gpu_work.h"
#include "render_device.h"
#include "shadow_scene.h"

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstdint>
#include <memory>

namespace psx::render {

// record.frag's Params shadow fields.
struct ShadowUniform {
  std::array<float, 4> view{};                // focal, centre (VRAM), strength
  std::array<std::array<float, 4>, 3> rows{}; // the light's view position of a view position: rows . view + w
  std::array<float, 4> map{};                 // the map's origin across the light, texels a world unit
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
  RenderDevice &device_;
  SDL_GPUGraphicsPipeline *pipeline_ = nullptr;
  SDL_GPUTexture *map_ = nullptr;
  SDL_GPUTexture *depth_ = nullptr;
  SDL_GPUBuffer *corners_ = nullptr;
  std::uint32_t cornerBytes_ = 0;
  SDL_GPUTransferBuffer *upload_ = nullptr;
  std::uint32_t uploadBytes_ = 0;
  std::weak_ptr<const present::ShadowScene> drawn_;
};

} // namespace psx::render
