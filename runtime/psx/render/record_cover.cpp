// record_cover.cpp — RecordCover. See record_cover.h.
#include "record_cover.h"

#include "psxport_generated/render_shaders.h"
#include "render_check.h"

#include <algorithm>
#include <cstring>
#include <limits>

namespace psx::render {
namespace {

constexpr ShaderCode kCoverVertex{spv_g_cover_vert, spv_g_cover_vert_len, {0, 2, 3}, PSXPORT_MSL(cover_vert)};
constexpr std::uint32_t kNotResident = std::numeric_limits<std::uint32_t>::max();
constexpr std::size_t kReadingSet = 3;

// cover.vert's Cover uniform.
struct CoverUniform {
  std::array<std::array<float, 4>, 3> rows{};
  std::array<float, 4> view{};
  std::array<float, 4> eye{};
  std::array<float, 4> map{};
  std::array<float, 4> depth{};
  std::array<std::uint32_t, 4> run{};
};

SDL_GPUBuffer *storageBuffer(RenderDevice &device, SDL_GPUBuffer *old, std::uint32_t &capacity, std::uint32_t bytes) {
  if (old != nullptr && capacity >= bytes) {
    return old;
  }
  device.release(old);
  SDL_GPUBufferCreateInfo info = {};
  info.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
  info.size = std::max({bytes, 2 * capacity, 16u});
  capacity = info.size;
  SDL_GPUBuffer *buffer = SDL_CreateGPUBuffer(device.handle(), &info);
  GPUCHK(buffer, "cover storage buffer");
  return buffer;
}

} // namespace

RecordCover::RecordCover(RenderDevice &device, const Setup &setup) : device_(device) {
  for (std::size_t set = 0; set < 2; set++) {
    const ShaderCode &fragment = set == 0 ? *setup.writing : *setup.reading;
    pipelines_.at(set * kReadingSet) =
        device_.makePipeline(kCoverVertex, fragment, setup.format, nullptr, nullptr, nullptr, setup.fetches);
    pipelines_.at(set * kReadingSet + 1) =
        device_.makePipeline(kCoverVertex, fragment, setup.format, nullptr, nullptr, &setup.object, setup.fetches);
    pipelines_.at(set * kReadingSet + 2) =
        device_.makePipeline(kCoverVertex, fragment, setup.format, nullptr, nullptr, &setup.slot, setup.fetches);
  }
}

RecordCover::~RecordCover() {
  for (SDL_GPUGraphicsPipeline *&pipeline : pipelines_) {
    device_.release(pipeline);
  }
  device_.release(triangles_);
  device_.release(cells_);
  device_.release(upload_);
}

std::uint32_t RecordCover::residentFirst(const present::GroundCover *cover) const {
  for (const Resident &resident : residents_) {
    const std::shared_ptr<const present::GroundCover> held = resident.cover.lock();
    if (held.get() == cover) {
      return resident.first;
    }
  }
  return kNotResident;
}

void RecordCover::prepare(SDL_GPUCommandBuffer *cmd, const gpu::RecordRasterPlan &plan, GpuWork &work) {
  viewCells_.clear();
  cellWords_.clear();
  if (plan.coverRuns.empty()) {
    return;
  }
  // A mesh the buffer does not hold lays out every mesh the plan draws again.
  const bool resident = std::ranges::all_of(plan.covers, [this](const auto &view) {
    return residentFirst(view->cover.get()) != kNotResident;
  });
  std::vector<std::shared_ptr<const present::GroundCover>> laid;
  std::uint32_t triangles = 0;
  if (!resident) {
    residents_.clear();
    for (const auto &view : plan.covers) {
      if (std::ranges::find(laid, view->cover) == laid.end()) {
        residents_.push_back({.cover = view->cover, .first = triangles});
        triangles += static_cast<std::uint32_t>(view->cover->triangles.size());
        laid.push_back(view->cover);
      }
    }
    triangles_ = storageBuffer(
        device_, triangles_, triangleCapacity_, triangles * static_cast<std::uint32_t>(sizeof(present::CoverTriangle)));
  }
  for (const auto &view : plan.covers) {
    viewCells_.push_back(static_cast<std::uint32_t>(cellWords_.size()));
    const std::uint32_t first = residentFirst(view->cover.get());
    std::uint32_t start = 0;
    for (const present::CoverCell &cell : view->cells) {
      cellWords_.push_back({cell.first + first, start});
      start += cell.count;
    }
    cellWords_.push_back({0, start});
  }
  const auto triangleBytes = triangles * static_cast<std::uint32_t>(sizeof(present::CoverTriangle));
  const auto cellBytes = static_cast<std::uint32_t>(cellWords_.size() * sizeof(cellWords_[0]));
  cells_ = storageBuffer(device_, cells_, cellCapacity_, cellBytes);
  const std::uint32_t bytes = triangleBytes + cellBytes;
  if (upload_ == nullptr || uploadBytes_ < bytes) {
    device_.release(upload_);
    uploadBytes_ = std::max(bytes, 2 * uploadBytes_);
    upload_ = device_.makeTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, uploadBytes_);
  }
  auto *staging = static_cast<std::uint8_t *>(SDL_MapGPUTransferBuffer(device_.handle(), upload_, true));
  GPUCHK(staging, "cover upload map");
  std::uint8_t *at = staging;
  for (const auto &cover : laid) {
    const std::size_t size = cover->triangles.size() * sizeof(present::CoverTriangle);
    std::memcpy(at, cover->triangles.data(), size);
    at += size;
  }
  std::memcpy(at, cellWords_.data(), cellBytes);
  SDL_UnmapGPUTransferBuffer(device_.handle(), upload_);
  SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
  if (triangleBytes != 0) {
    const SDL_GPUTransferBufferLocation source = {upload_, 0};
    const SDL_GPUBufferRegion destination = {triangles_, 0, triangleBytes};
    SDL_UploadToGPUBuffer(copy, &source, &destination, true);
  }
  const SDL_GPUTransferBufferLocation source = {upload_, triangleBytes};
  const SDL_GPUBufferRegion destination = {cells_, 0, cellBytes};
  SDL_UploadToGPUBuffer(copy, &source, &destination, true);
  SDL_EndGPUCopyPass(copy);
  work.uploadBytes += bytes;
}

void RecordCover::draw(SDL_GPUCommandBuffer *cmd,
                       SDL_GPURenderPass *pass,
                       const gpu::RecordRasterPlan &plan,
                       const gpu::RecordShape &shape,
                       bool depthTarget,
                       bool reads,
                       SDL_GPUBuffer *ops,
                       const SDL_Rect &whole,
                       GpuWork &work) {
  const gpu::RecordCoverRun &run = plan.coverRuns.at(shape.param);
  const present::CoverView &view = *plan.covers.at(run.view);
  const std::uint32_t first = viewCells_.at(run.view) + run.firstCell;
  const std::uint32_t count = cellWords_.at(first + run.cells)[1] - cellWords_.at(first)[1];
  if (count == 0) {
    return;
  }
  const std::uint32_t flags = plan.ops[shape.op][gpu::kOpFlags];
  const std::size_t index = (reads ? kReadingSet : 0) + (!depthTarget                          ? 0
                                                         : (flags & gpu::kOpDepthObject) != 0u ? 1
                                                                                               : 2);
  CoverUniform uniform;
  const present::SceneCamera &camera = view.camera;
  for (std::size_t r = 0; r < 3; r++) {
    uniform.rows.at(r) = {camera.rotation.at(r * 3),
                          camera.rotation.at(r * 3 + 1),
                          camera.rotation.at(r * 3 + 2),
                          camera.translation.at(r)};
  }
  uniform.view = {camera.focal, camera.centreX, camera.centreY, view.nearest};
  uniform.eye = {view.eye[0], view.eye[1], view.eye[2], view.reach};
  uniform.map = {shape.corners[0].x, shape.corners[0].y, shape.corners[0].u, 0.0F};
  uniform.depth = {run.nearDepth, run.farDepth, 0.0F, 0.0F};
  uniform.run = {first, run.cells, shape.op, shape.mapping};
  SDL_BindGPUGraphicsPipeline(pass, pipelines_.at(index));
  ++work.pipelineBinds;
  SDL_GPUBuffer *buffers[3] = {ops, triangles_, cells_};
  SDL_BindGPUVertexStorageBuffers(pass, 0, buffers, 3);
  SDL_PushGPUVertexUniformData(cmd, 1, &uniform, sizeof(uniform));
  const SDL_Rect scissor{shape.x0, shape.y0, shape.x1 - shape.x0, shape.y1 - shape.y0};
  SDL_SetGPUScissor(pass, &scissor);
  SDL_DrawGPUPrimitives(pass, 3 * count, 1, 0, 0);
  SDL_SetGPUScissor(pass, &whole);
  ++work.draws;
  work.triangles += count;
}

} // namespace psx::render
