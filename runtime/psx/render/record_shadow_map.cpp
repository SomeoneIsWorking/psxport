// record_shadow_map.cpp — RecordShadowMap. See record_shadow_map.h.
#include "record_shadow_map.h"

#include <lucent/rotation.h>

#include "psxport_generated/render_shaders.h"
#include "render_check.h"

#include <algorithm>
#include <cstring>

namespace psx::render {
namespace {

constexpr ShaderCode kShadowVertex{spv_g_shadow_vert, spv_g_shadow_vert_len, {0, 1, 1}, PSXPORT_MSL(shadow_vert)};
constexpr ShaderCode kShadowFragment{spv_g_shadow_frag, spv_g_shadow_frag_len, {0, 0, 0}, PSXPORT_MSL(shadow_frag)};
constexpr SDL_GPUTextureFormat kMapFormat = SDL_GPU_TEXTUREFORMAT_R32_FLOAT;
// The light's screen the map covers around its centre, in its pixels, and the map's texels a side.
constexpr float kReachX = 480.0F;
constexpr float kReachY = 360.0F;
constexpr int kMapWidth = 2048;
constexpr int kMapHeight = 1536;
constexpr float kTexelsAPixel = static_cast<float>(kMapWidth) / (2.0F * kReachX);
static_assert(kMapHeight == static_cast<int>(2.0F * kReachY * kTexelsAPixel));

// A caster's corner: its place on the light's screen, its 1/z from the light.
struct Corner {
  float x = 0.0F;
  float y = 0.0F;
  float inverseZ = 0.0F;
  float unused = 0.0F;
};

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
  map_ = device_.makeTexture(
      {kMapWidth, kMapHeight}, kMapFormat, SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
  depth_ = device_.makeTexture({kMapWidth, kMapHeight}, depth, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET);
}

RecordShadowMap::~RecordShadowMap() {
  device_.release(pipeline_);
  device_.release(map_);
  device_.release(depth_);
  device_.release(corners_);
  device_.release(upload_);
}

void RecordShadowMap::draw(SDL_GPUCommandBuffer *cmd,
                           const std::shared_ptr<const present::ShadowScene> &scene,
                           GpuWork &work) {
  if (!drawn_.owner_before(scene) && !scene.owner_before(drawn_) && !drawn_.expired()) {
    return;
  }
  drawn_ = scene;
  const present::SceneCamera &light = scene->light.camera;
  const std::size_t count = 3 * scene->casters.size();
  const auto bytes = static_cast<std::uint32_t>(std::max<std::size_t>(count, 1) * sizeof(Corner));
  if (corners_ == nullptr || cornerBytes_ < bytes) {
    device_.release(corners_);
    cornerBytes_ = std::max(bytes, 2 * cornerBytes_);
    SDL_GPUBufferCreateInfo info = {};
    info.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
    info.size = cornerBytes_;
    corners_ = SDL_CreateGPUBuffer(device_.handle(), &info);
    GPUCHK(corners_, "shadow casters");
  }
  if (upload_ == nullptr || uploadBytes_ < bytes) {
    device_.release(upload_);
    uploadBytes_ = std::max(bytes, 2 * uploadBytes_);
    upload_ = device_.makeTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, uploadBytes_);
  }
  auto *staging = static_cast<Corner *>(SDL_MapGPUTransferBuffer(device_.handle(), upload_, true));
  GPUCHK(staging, "shadow casters map");
  for (std::size_t c = 0; c < scene->casters.size(); ++c) {
    const present::ShadowCaster &caster = scene->casters[c];
    for (std::size_t n = 0; n < 3; ++n) {
      staging[3 * c + n] = {caster.x.at(n), caster.y.at(n), 1.0F / caster.z.at(n), 0.0F};
    }
  }
  SDL_UnmapGPUTransferBuffer(device_.handle(), upload_);
  SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
  const SDL_GPUTransferBufferLocation source = {upload_, 0};
  const SDL_GPUBufferRegion destination = {corners_, 0, bytes};
  SDL_UploadToGPUBuffer(copy, &source, &destination, true);
  SDL_EndGPUCopyPass(copy);

  SDL_GPUColorTargetInfo colour = {};
  colour.texture = map_;
  colour.load_op = SDL_GPU_LOADOP_CLEAR;
  colour.store_op = SDL_GPU_STOREOP_STORE;
  SDL_GPUDepthStencilTargetInfo depth = {};
  depth.texture = depth_;
  depth.clear_depth = 0.0F;
  depth.load_op = SDL_GPU_LOADOP_CLEAR;
  depth.store_op = SDL_GPU_STOREOP_DONT_CARE;
  depth.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
  depth.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
  SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(cmd, &colour, 1, &depth);
  if (count > 0) {
    const std::array<float, 4> area{light.centreX - kReachX, light.centreY - kReachY, 2.0F * kReachX, 2.0F * kReachY};
    SDL_PushGPUVertexUniformData(cmd, 0, area.data(), sizeof(area));
    SDL_BindGPUGraphicsPipeline(pass, pipeline_);
    SDL_BindGPUVertexStorageBuffers(pass, 0, &corners_, 1);
    SDL_DrawGPUPrimitives(pass, static_cast<std::uint32_t>(count), 1, 0, 0);
    ++work.pipelineBinds;
    ++work.draws;
    work.triangles += scene->casters.size();
  }
  SDL_EndGPURenderPass(pass);
  ++work.renderPasses;
  work.uploadBytes += bytes;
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
  u.light = {l.focal, l.centreX, l.centreY, 0.0F};
  u.map = {l.centreX - kReachX, l.centreY - kReachY, kTexelsAPixel, 0.0F};
  return u;
}

} // namespace psx::render
