// record_cover.cpp — RecordCover. See record_cover.h.
#include "record_cover.h"

#include "psxport_generated/render_shaders.h"
#include "render_check.h"

#include <algorithm>
#include <cstring>

namespace psx::render {
namespace {

constexpr ShaderCode kCoverVertex{spv_g_cover_vert, spv_g_cover_vert_len, {0, 2, 2}, PSXPORT_MSL(cover_vert)};

// cover.vert's View.
struct ViewUniform {
  std::array<std::array<float, 4>, 3> rows{}; // the view's camera: view = rows . world + w
  std::array<float, 4> view{};                // focal, centre (drawing coordinates), nearest
  std::array<float, 4> eye{};                 // world, the lawn's scale
  std::array<float, 4> map{};                 // target pixel = drawing coordinate * x + (y, z)
  std::array<float, 4> reach{};               // whole, bent, gone
  std::array<float, 4> ground{};              // fade from, fade to, far from, far back
  std::array<float, 4> motion{};              // the sway's phase and size, a foot's reach
  std::array<std::array<float, 4>, present::kCoverFeet> feet{};
  std::array<std::uint32_t, 4> draw{}; // its op, mapping
};

ViewUniform uniformOf(const present::CoverView &view, const gpu::RecordShape &shape) {
  ViewUniform u;
  const present::SceneCamera &camera = view.camera;
  for (std::size_t r = 0; r < 3; r++) {
    u.rows.at(r) = {camera.rotation.at(r * 3),
                    camera.rotation.at(r * 3 + 1),
                    camera.rotation.at(r * 3 + 2),
                    camera.translation.at(r)};
  }
  u.view = {camera.focal, camera.centreX, camera.centreY, view.nearest};
  u.eye = {view.eye[0], view.eye[1], view.eye[2], view.unit};
  u.map = {shape.corners[0].x, shape.corners[0].y, shape.corners[0].u, 0.0F};
  u.reach = {view.whole, view.bent, view.gone, 0.0F};
  u.ground = {view.fadeFrom, view.fadeTo, view.farFrom, view.farBack};
  u.motion = {view.wind, view.sway, view.press, 0.0F};
  u.feet = view.feet;
  u.draw = {shape.op, shape.mapping, 0, 0};
  return u;
}

} // namespace

RecordCover::RecordCover(RenderDevice &device, const Setup &setup)
    : device_(device),
      pipeline_(device.makePipeline(
          kCoverVertex, *setup.fragment, setup.format, nullptr, nullptr, &setup.depth, setup.fetches)) {}

RecordCover::~RecordCover() {
  device_.release(pipeline_);
  for (Resident &resident : residents_) {
    device_.release(resident.tufts);
  }
  device_.release(runs_);
  device_.release(upload_);
}

SDL_GPUBuffer *
RecordCover::reside(SDL_GPUCopyPass *copy, const std::shared_ptr<const present::GroundCover> &cover, GpuWork &work) {
  const auto held = std::ranges::find_if(residents_, [&cover](const Resident &resident) {
    return resident.cover.lock() == cover;
  });
  if (held != residents_.end()) {
    return held->tufts;
  }
  const auto bytes = static_cast<std::uint32_t>(cover->tufts.size() * sizeof(present::CoverTuft));
  SDL_GPUBufferCreateInfo info = {};
  info.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
  info.size = bytes;
  SDL_GPUBuffer *tufts = SDL_CreateGPUBuffer(device_.handle(), &info);
  GPUCHK(tufts, "cover tufts");
  SDL_GPUTransferBuffer *staging = device_.makeTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, bytes);
  void *mapped = SDL_MapGPUTransferBuffer(device_.handle(), staging, false);
  GPUCHK(mapped, "cover tufts map");
  std::memcpy(mapped, cover->tufts.data(), bytes);
  SDL_UnmapGPUTransferBuffer(device_.handle(), staging);
  const SDL_GPUTransferBufferLocation source = {staging, 0};
  const SDL_GPUBufferRegion destination = {tufts, 0, bytes};
  SDL_UploadToGPUBuffer(copy, &source, &destination, false);
  device_.release(staging);
  work.uploadBytes += bytes;
  residents_.push_back({.cover = cover, .tufts = tufts});
  return tufts;
}

void RecordCover::prepare(SDL_GPUCommandBuffer *cmd, const gpu::RecordRasterPlan &plan, GpuWork &work) {
  placed_.clear();
  commands_.clear();
  if (plan.covers.empty()) {
    return;
  }
  std::erase_if(residents_, [this](Resident &resident) {
    if (!resident.cover.expired()) {
      return false;
    }
    device_.release(resident.tufts);
    return true;
  });
  SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
  for (const gpu::RecordRasterPlan::Cover &cover : plan.covers) {
    Placed placed{.tufts = reside(copy, cover.view->cover, work),
                  .firstRun = static_cast<std::uint32_t>(commands_.size())};
    for (const present::CoverRun &run : cover.view->runs) {
      if (run.right < cover.left || run.left > cover.right) {
        continue;
      }
      ++placed.runs;
      const std::uint32_t vertices = run.blades * (run.curved ? gpu::kCoverCurvedVertices : 3U);
      commands_.push_back({.num_vertices = vertices,
                           .num_instances = run.count,
                           .first_vertex = run.curved ? 0U : gpu::kCoverStraight,
                           .first_instance = run.first});
      placed.triangles += static_cast<std::uint64_t>(vertices / 3) * run.count;
    }
    placed_.push_back(placed);
  }
  const auto bytes = static_cast<std::uint32_t>(commands_.size() * sizeof(SDL_GPUIndirectDrawCommand));
  if (bytes == 0) {
    SDL_EndGPUCopyPass(copy);
    return;
  }
  if (runs_ == nullptr || runBytes_ < bytes) {
    device_.release(runs_);
    device_.release(upload_);
    runBytes_ = std::max(bytes, 2 * runBytes_);
    SDL_GPUBufferCreateInfo info = {};
    info.usage = SDL_GPU_BUFFERUSAGE_INDIRECT;
    info.size = runBytes_;
    runs_ = SDL_CreateGPUBuffer(device_.handle(), &info);
    GPUCHK(runs_, "cover runs");
    upload_ = device_.makeTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, runBytes_);
  }
  void *mapped = SDL_MapGPUTransferBuffer(device_.handle(), upload_, true);
  GPUCHK(mapped, "cover runs map");
  std::memcpy(mapped, commands_.data(), bytes);
  SDL_UnmapGPUTransferBuffer(device_.handle(), upload_);
  const SDL_GPUTransferBufferLocation source = {upload_, 0};
  const SDL_GPUBufferRegion destination = {runs_, 0, bytes};
  SDL_UploadToGPUBuffer(copy, &source, &destination, true);
  SDL_EndGPUCopyPass(copy);
  work.uploadBytes += bytes;
}

void RecordCover::draw(SDL_GPUCommandBuffer *cmd,
                       SDL_GPURenderPass *pass,
                       const gpu::RecordRasterPlan &plan,
                       const gpu::RecordShape &shape,
                       SDL_GPUBuffer *ops,
                       const SDL_Rect &whole,
                       GpuWork &work) const {
  const Placed &placed = placed_.at(shape.param);
  if (placed.runs == 0) {
    return;
  }
  const ViewUniform uniform = uniformOf(*plan.covers.at(shape.param).view, shape);
  SDL_PushGPUVertexUniformData(cmd, 1, &uniform, sizeof(uniform));
  SDL_BindGPUGraphicsPipeline(pass, pipeline_);
  ++work.pipelineBinds;
  const std::array<SDL_GPUBuffer *, 2> buffers{ops, placed.tufts};
  SDL_BindGPUVertexStorageBuffers(pass, 0, buffers.data(), static_cast<Uint32>(buffers.size()));
  const SDL_Rect scissor{shape.x0, shape.y0, shape.x1 - shape.x0, shape.y1 - shape.y0};
  SDL_SetGPUScissor(pass, &scissor);
  SDL_DrawGPUPrimitivesIndirect(
      pass, runs_, placed.firstRun * static_cast<Uint32>(sizeof(SDL_GPUIndirectDrawCommand)), placed.runs);
  SDL_SetGPUScissor(pass, &whole);
  ++work.draws;
  work.triangles += placed.triangles;
}

} // namespace psx::render
