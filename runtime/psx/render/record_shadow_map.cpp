// record_shadow_map.cpp — RecordShadowMap. See record_shadow_map.h.
#include "record_shadow_map.h"

#include <lucent/rotation.h>

#include "psxport_generated/render_shaders.h"
#include "render_check.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace psx::render {
namespace {

constexpr ShaderCode kShadowVertex{spv_g_shadow_vert, spv_g_shadow_vert_len, {0, 1, 1}, PSXPORT_MSL(shadow_vert)};
constexpr ShaderCode kShadowFragment{spv_g_shadow_frag, spv_g_shadow_frag_len, {0, 0, 0}, PSXPORT_MSL(shadow_frag)};
constexpr SDL_GPUTextureFormat kMapFormat = SDL_GPU_TEXTUREFORMAT_R32_FLOAT;
constexpr int kMapWidth = 2048;
constexpr int kMapHeight = 1536; // each cascade's; the near one above the far one
// The near cascade spans this half width across the light, in world units: Spyro-sized things stay sharp whatever
// reach the far cascade is given.
constexpr double kNearReach = 2560.0;
constexpr int kCascades = 2;
// A receiver counts as its own caster's shadow unless the caster is nearer the light by this share of its depth, plus
// this many texels of the depth its surface gains across a texel (capped at this slope).
constexpr float kDepthBias = 0.004F;
constexpr float kSlopeTexels = 3.0F;
// What a texel without a caster holds: deeper than any receiver.
constexpr float kNoCaster = 1.0e30F;

// A draw's uniform: the map's area, the light's view position of a corner (rows . corner + w), its cascade.
struct Placement {
  std::array<float, 4> area{};
  std::array<std::array<float, 4>, 3> rows{};
  std::array<std::uint32_t, 4> half{};
  std::array<float, 4> behind{};
};

// Where the map lies across the light's view: its corner in the light's view x and y, and its texels a world unit.
struct MapFrame {
  float originX = 0.0F;
  float originY = 0.0F;
  float texels = 0.0F;
};

// The light's rotation is fixed, so view x and y less the camera's translation are world places; the map's corner sits
// on whole texels of them, nearest the camera's axis less half the map.
MapFrame frame(const present::ShadowLight &light, bool near) {
  const double reach = near ? std::min<double>(kNearReach, light.reach) : light.reach;
  const double texel = 2.0 * reach / kMapWidth;
  const auto corner = [texel](float translation, int halfTexels) {
    const double axis = std::round(-static_cast<double>(translation) / texel) - halfTexels;
    return static_cast<float>((axis * texel) + translation);
  };
  return {.originX = corner(light.camera.translation[0], kMapWidth / 2),
          .originY = corner(light.camera.translation[1], kMapHeight / 2),
          .texels = static_cast<float>(1.0 / texel)};
}

SDL_GPUTextureFormat depthFormat(SDL_GPUDevice *device) {
  return SDL_GPUTextureSupportsFormat(
             device, SDL_GPU_TEXTUREFORMAT_D32_FLOAT, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET)
             ? SDL_GPU_TEXTUREFORMAT_D32_FLOAT
             : SDL_GPU_TEXTUREFORMAT_D16_UNORM;
}

} // namespace

RecordShadowMap::RecordShadowMap(RenderDevice &device) : device_(device) {
  const SDL_GPUTextureFormat depth = depthFormat(device.handle());
  RenderDevice::DepthTarget nearest;
  nearest.format = depth;
  nearest.state.enable_depth_test = true;
  nearest.state.enable_depth_write = true;
  // 1/z: nearer larger.
  nearest.state.compare_op = SDL_GPU_COMPAREOP_GREATER;
  pipeline_ = device_.makePipeline(kShadowVertex, kShadowFragment, kMapFormat, nullptr, nullptr, &nearest);
  map_ = device_.makeTexture({kMapWidth, kCascades * kMapHeight},
                             kMapFormat,
                             SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
  depth_ = device_.makeTexture({kMapWidth, kCascades * kMapHeight}, depth, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET);
}

RecordShadowMap::~RecordShadowMap() {
  device_.release(pipeline_);
  device_.release(map_);
  device_.release(depth_);
  device_.release(corners_);
  device_.release(upload_);
  device_.release(runBuffer_);
  device_.release(runUpload_);
}

bool RecordShadowMap::resident(const present::ShadowMesh *mesh) const {
  const auto found = residents_.find(mesh);
  return found != residents_.end() && found->second.mesh.lock().get() == mesh;
}

std::uint32_t RecordShadowMap::upload(SDL_GPUCommandBuffer *cmd, const present::ShadowScene &scene, GpuWork &work) {
  std::vector<std::shared_ptr<const present::ShadowMesh>> added;
  std::uint32_t addedCorners = 0;
  for (const present::ShadowPlacement &placement : scene.placed) {
    const present::ShadowMesh *mesh = placement.mesh.get();
    if (!resident(mesh) && std::ranges::find(added, placement.mesh) == added.end()) {
      added.push_back(placement.mesh);
      addedCorners += static_cast<std::uint32_t>(mesh->corners.size());
    }
  }
  const auto casterCorners = static_cast<std::uint32_t>(3 * scene.casters.size());
  std::uint32_t from = residentEnd_;
  if (residentEnd_ + addedCorners + casterCorners > capacity_) {
    // Full: the meshes a scene still holds are laid out again from the start, in a buffer twice what they need.
    std::uint32_t live = addedCorners;
    for (auto at = residents_.begin(); at != residents_.end();) {
      if (const std::shared_ptr<const present::ShadowMesh> mesh = at->second.mesh.lock()) {
        added.push_back(mesh);
        live += at->second.count;
        ++at;
      } else {
        at = residents_.erase(at);
      }
    }
    residents_.clear();
    residentEnd_ = 0;
    from = 0;
    device_.release(corners_);
    capacity_ = std::max<std::uint32_t>(2 * (live + casterCorners), 1);
    SDL_GPUBufferCreateInfo info = {};
    info.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
    info.size = capacity_ * static_cast<std::uint32_t>(sizeof(Corner));
    corners_ = SDL_CreateGPUBuffer(device_.handle(), &info);
    GPUCHK(corners_, "shadow casters");
  }
  staged_.clear();
  for (const std::shared_ptr<const present::ShadowMesh> &mesh : added) {
    const auto count = static_cast<std::uint32_t>(mesh->corners.size());
    residents_[mesh.get()] = {.mesh = mesh, .first = residentEnd_, .count = count};
    residentEnd_ += count;
    for (const std::array<float, 3> &corner : mesh->corners) {
      staged_.push_back({corner[0], corner[1], corner[2], 0.0F});
    }
  }
  // A light draw's casters are places on the light's screen: their view positions from it.
  const present::SceneCamera &light = scene.light.camera;
  for (const present::ShadowCaster &caster : scene.casters) {
    for (std::size_t n = 0; n < 3; ++n) {
      const float z = caster.z.at(n);
      staged_.push_back({(caster.x.at(n) - light.centreX) * z / light.focal,
                         (caster.y.at(n) - light.centreY) * z / light.focal,
                         z,
                         0.0F});
    }
  }
  if (staged_.empty()) {
    return residentEnd_;
  }
  const auto bytes = static_cast<std::uint32_t>(staged_.size() * sizeof(Corner));
  if (upload_ == nullptr || uploadBytes_ < bytes) {
    device_.release(upload_);
    uploadBytes_ = std::max(bytes, 2 * uploadBytes_);
    upload_ = device_.makeTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, uploadBytes_);
  }
  void *staging = SDL_MapGPUTransferBuffer(device_.handle(), upload_, true);
  GPUCHK(staging, "shadow casters map");
  std::memcpy(staging, staged_.data(), bytes);
  SDL_UnmapGPUTransferBuffer(device_.handle(), upload_);
  SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
  const SDL_GPUTransferBufferLocation source = {upload_, 0};
  const SDL_GPUBufferRegion destination = {corners_, from * static_cast<std::uint32_t>(sizeof(Corner)), bytes};
  // Not cycled: the resident meshes before `from` stay.
  SDL_UploadToGPUBuffer(copy, &source, &destination, false);
  SDL_EndGPUCopyPass(copy);
  work.uploadBytes += bytes;
  return residentEnd_;
}

void RecordShadowMap::group(const present::ShadowScene &scene, std::uint32_t casters) {
  groups_.clear();
  runs_.clear();
  const auto add = [this](std::uint32_t first, std::uint32_t count) {
    runs_.push_back({.num_vertices = count, .num_instances = 1, .first_vertex = first, .first_instance = 0});
    ++groups_.back().count;
  };
  // The light's view position of a world point: Rl world + Tl; of a placed corner, Rl (R corner + t) + Tl.
  const present::SceneCamera &light = scene.light.camera;
  const present::ShadowPlacement *last = nullptr;
  for (const present::ShadowPlacement &placement : scene.placed) {
    const Resident &at = residents_.at(placement.mesh.get());
    if (at.count == 0) {
      continue;
    }
    if (last == nullptr || last->rotation != placement.rotation || last->translation != placement.translation) {
      Group &group = groups_.emplace_back(Group{.first = static_cast<std::uint32_t>(runs_.size())});
      for (std::size_t r = 0; r < 3; ++r) {
        float offset = light.translation.at(r);
        for (std::size_t c = 0; c < 3; ++c) {
          float m = 0.0F;
          for (std::size_t k = 0; k < 3; ++k) {
            m += light.rotation.at((r * 3) + k) * placement.rotation.at((k * 3) + c);
          }
          group.rows.at(r).at(c) = m;
          offset += light.rotation.at((r * 3) + c) * placement.translation.at(c);
        }
        group.rows.at(r).at(3) = offset;
      }
    }
    last = &placement;
    add(at.first, at.count);
  }
  if (!scene.casters.empty()) {
    groups_.push_back({.rows = {{{1.0F, 0.0F, 0.0F, 0.0F}, {0.0F, 1.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 1.0F, 0.0F}}},
                       .first = static_cast<std::uint32_t>(runs_.size())});
    add(casters, static_cast<std::uint32_t>(3 * scene.casters.size()));
  }
}

void RecordShadowMap::uploadRuns(SDL_GPUCommandBuffer *cmd, GpuWork &work) {
  if (runs_.empty()) {
    return;
  }
  const auto bytes = static_cast<std::uint32_t>(runs_.size() * sizeof(SDL_GPUIndirectDrawCommand));
  if (runBuffer_ == nullptr || runBytes_ < bytes) {
    device_.release(runBuffer_);
    device_.release(runUpload_);
    runBytes_ = std::max(bytes, 2 * runBytes_);
    SDL_GPUBufferCreateInfo info = {};
    info.usage = SDL_GPU_BUFFERUSAGE_INDIRECT;
    info.size = runBytes_;
    runBuffer_ = SDL_CreateGPUBuffer(device_.handle(), &info);
    GPUCHK(runBuffer_, "shadow runs");
    runUpload_ = device_.makeTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, runBytes_);
  }
  void *staging = SDL_MapGPUTransferBuffer(device_.handle(), runUpload_, true);
  GPUCHK(staging, "shadow runs map");
  std::memcpy(staging, runs_.data(), bytes);
  SDL_UnmapGPUTransferBuffer(device_.handle(), runUpload_);
  SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
  const SDL_GPUTransferBufferLocation source = {runUpload_, 0};
  const SDL_GPUBufferRegion destination = {runBuffer_, 0, bytes};
  SDL_UploadToGPUBuffer(copy, &source, &destination, true);
  SDL_EndGPUCopyPass(copy);
  work.uploadBytes += bytes;
}

void RecordShadowMap::draw(SDL_GPUCommandBuffer *cmd,
                           const std::shared_ptr<const present::ShadowScene> &scene,
                           GpuWork &work) {
  if (!drawn_.owner_before(scene) && !scene.owner_before(drawn_) && !drawn_.expired()) {
    return;
  }
  drawn_ = scene;
  const std::uint32_t casters = upload(cmd, *scene, work);
  group(*scene, casters);
  uploadRuns(cmd, work);

  SDL_GPUColorTargetInfo colour = {};
  colour.texture = map_;
  colour.load_op = SDL_GPU_LOADOP_CLEAR;
  colour.clear_color = {kNoCaster, 0.0F, 0.0F, 0.0F};
  colour.store_op = SDL_GPU_STOREOP_STORE;
  SDL_GPUDepthStencilTargetInfo depth = {};
  depth.texture = depth_;
  depth.clear_depth = 0.0F;
  depth.load_op = SDL_GPU_LOADOP_CLEAR;
  depth.store_op = SDL_GPU_STOREOP_DONT_CARE;
  depth.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
  depth.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
  SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(cmd, &colour, 1, &depth);
  if (!groups_.empty()) {
    Placement uniform;
    uniform.behind[0] = scene->light.behind;
    SDL_BindGPUGraphicsPipeline(pass, pipeline_);
    SDL_BindGPUVertexStorageBuffers(pass, 0, &corners_, 1);
    ++work.pipelineBinds;
    std::uint64_t corners = 0;
    for (const SDL_GPUIndirectDrawCommand &run : runs_) {
      corners += run.num_vertices;
    }
    for (std::uint32_t cascade = 0; cascade < kCascades; ++cascade) {
      const MapFrame map = frame(scene->light, cascade == 0);
      uniform.area = {map.originX,
                      map.originY,
                      static_cast<float>(kMapWidth) / map.texels,
                      static_cast<float>(kMapHeight) / map.texels};
      uniform.half = {cascade, 0, 0, 0};
      const SDL_Rect scissor = {0, static_cast<int>(cascade) * kMapHeight, kMapWidth, kMapHeight};
      SDL_SetGPUScissor(pass, &scissor);
      for (const Group &group : groups_) {
        uniform.rows = group.rows;
        SDL_PushGPUVertexUniformData(cmd, 0, &uniform, sizeof(uniform));
        SDL_DrawGPUPrimitivesIndirect(
            pass, runBuffer_, group.first * static_cast<Uint32>(sizeof(SDL_GPUIndirectDrawCommand)), group.count);
        ++work.draws;
      }
      work.triangles += corners / 3;
    }
  }
  SDL_EndGPURenderPass(pass);
  ++work.renderPasses;
}

ShadowUniform RecordShadowMap::uniform(const present::SceneCamera &view, const present::ShadowLight &light) {
  // light = Rl (Rv^-1 (view - Tv)) + Tl = M view + (Tl - M Tv), M = Rl Rv^-1. A title's matrix may scale a row (a
  // display's vertical scale), so Rv is inverted, not transposed.
  const present::SceneCamera &l = light.camera;
  lucent::rotation::Matrix3 rotation{};
  for (std::size_t r = 0; r < 3; ++r) {
    for (std::size_t c = 0; c < 3; ++c) {
      rotation.at(r).at(c) = view.rotation.at(r * 3 + c);
    }
  }
  const lucent::rotation::Matrix3 inverse = lucent::rotation::inverse(rotation).value_or(lucent::rotation::Matrix3{});
  ShadowUniform u;
  u.view = {view.focal, view.centreX, view.centreY, light.strength};
  for (std::size_t r = 0; r < 3; ++r) {
    float offset = l.translation.at(r);
    for (std::size_t c = 0; c < 3; ++c) {
      double m = 0.0;
      for (std::size_t k = 0; k < 3; ++k) {
        m += l.rotation.at(r * 3 + k) * inverse.at(k).at(c);
      }
      u.rows.at(r).at(c) = static_cast<float>(m);
      offset -= static_cast<float>(m) * view.translation.at(c);
    }
    u.rows.at(r).at(3) = offset;
  }
  const MapFrame near = frame(light, true);
  const MapFrame far = frame(light, false);
  u.map = {near.originX, near.originY, near.texels, light.behind};
  u.far = {far.originX, far.originY, far.texels, static_cast<float>(kMapHeight)};
  // A share of a depth near or behind the camera is no bias: there it is the near cascade's reach's.
  u.bias = {kDepthBias,
            kSlopeTexels,
            light.grazing,
            light.behind > 0.0F ? kDepthBias * static_cast<float>(kNearReach) : 0.0F};
  return u;
}

} // namespace psx::render
