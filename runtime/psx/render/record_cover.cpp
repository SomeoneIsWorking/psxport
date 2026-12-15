// record_cover.cpp — RecordCover. See record_cover.h.
#include "record_cover.h"

#include "psxport_generated/render_shaders.h"
#include "render_check.h"

#include <lucent/log.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace psx::render {
namespace {

constexpr ShaderCode kCoverVertex{spv_g_cover_vert, spv_g_cover_vert_len, {0, 1, 3}, PSXPORT_MSL(cover_vert)};
constexpr std::uint32_t kNotResident = std::numeric_limits<std::uint32_t>::max();
constexpr std::size_t kReadingSet = 3;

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
  device_.release(draws_);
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
  drawWords_.clear();
  for (std::vector<Placed> &placed : placed_) {
    placed.clear();
  }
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
  // Each plane's cover shapes in shape order, numbered on through the planes: consecutive ones draw as one.
  std::uint32_t candidates = 0;
  for (std::size_t p = 0; p < plan.shapes.size(); p++) {
    const std::vector<gpu::RecordShape> &shapes = plan.shapes.at(p);
    for (std::size_t s = 0; s < shapes.size(); s++) {
      const gpu::RecordShape &shape = shapes[s];
      if (shape.kind != gpu::kShapeCover) {
        continue;
      }
      const gpu::RecordCoverRun &run = plan.coverRuns.at(shape.param);
      const present::CoverView &view = *plan.covers.at(run.view);
      const std::uint32_t firstCell = viewCells_.at(run.view) + run.firstCell;
      const std::uint32_t count = cellWords_.at(firstCell + run.cells)[1] - cellWords_.at(firstCell)[1];
      placed_.at(p).push_back({.shape = static_cast<std::uint32_t>(s), .first = candidates, .count = count});
      if (count == 0) {
        continue;
      }
      Draw draw;
      const present::SceneCamera &camera = view.camera;
      for (std::size_t r = 0; r < 3; r++) {
        draw.rows.at(r) = {camera.rotation.at(r * 3),
                           camera.rotation.at(r * 3 + 1),
                           camera.rotation.at(r * 3 + 2),
                           camera.translation.at(r)};
      }
      draw.view = {camera.focal, camera.centreX, camera.centreY, view.nearest};
      draw.eye = {view.eye[0], view.eye[1], view.eye[2], view.reach};
      draw.map = {shape.corners[0].x, shape.corners[0].y, shape.corners[0].u, 0.0F};
      draw.nearDepth = run.nearDepth;
      draw.farDepth = run.farDepth;
      draw.firstCell = firstCell;
      draw.cells = run.cells;
      draw.op = shape.op;
      draw.mapping = shape.mapping;
      draw.first = candidates;
      draw.wind = view.wind;
      draw.bend = view.bend;
      draw.feet = view.feet;
      drawWords_.push_back(draw);
      candidates += count;
    }
  }
  // cover.vert numbers its vertices in a signed index.
  constexpr auto kMaxCandidates = static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max() / 3);
  if (candidates > kMaxCandidates) {
    lucent::error("cover", "{} candidate cover triangles in one plan, past cover.vert's {}", candidates, kMaxCandidates);
    std::abort();
  }
  const auto triangleBytes = triangles * static_cast<std::uint32_t>(sizeof(present::CoverTriangle));
  const auto drawBytes = static_cast<std::uint32_t>(drawWords_.size() * sizeof(Draw));
  // Two cells a 16-byte word.
  const auto cellBytes = static_cast<std::uint32_t>(((cellWords_.size() + 1) / 2) * 16);
  draws_ = storageBuffer(device_, draws_, drawCapacity_, drawBytes + cellBytes);
  const std::uint32_t bytes = triangleBytes + drawBytes + cellBytes;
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
  std::memcpy(at, drawWords_.data(), drawBytes);
  at += drawBytes;
  std::memset(at, 0, cellBytes);
  std::memcpy(at, cellWords_.data(), cellWords_.size() * sizeof(cellWords_[0]));
  SDL_UnmapGPUTransferBuffer(device_.handle(), upload_);
  SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(cmd);
  if (triangleBytes != 0) {
    const SDL_GPUTransferBufferLocation source = {upload_, 0};
    const SDL_GPUBufferRegion destination = {triangles_, 0, triangleBytes};
    SDL_UploadToGPUBuffer(copy, &source, &destination, true);
  }
  const SDL_GPUTransferBufferLocation source = {upload_, triangleBytes};
  const SDL_GPUBufferRegion destination = {draws_, 0, drawBytes + cellBytes};
  SDL_UploadToGPUBuffer(copy, &source, &destination, true);
  SDL_EndGPUCopyPass(copy);
  work.uploadBytes += bytes;
}

bool RecordCover::draw(SDL_GPURenderPass *pass,
                       const gpu::RecordRasterPlan &plan,
                       std::size_t plane,
                       std::size_t from,
                       std::size_t end,
                       bool depthTarget,
                       bool object,
                       bool reads,
                       SDL_GPUBuffer *ops,
                       const SDL_Rect &whole,
                       GpuWork &work) const {
  const std::vector<Placed> &placed = placed_.at(plane);
  const auto first = std::ranges::lower_bound(placed, static_cast<std::uint32_t>(from), {}, &Placed::shape);
  const auto last = first + static_cast<std::ptrdiff_t>(end - from - 1);
  const std::uint32_t count = last->first + last->count - first->first;
  if (count == 0) {
    return false;
  }
  const std::vector<gpu::RecordShape> &shapes = plan.shapes.at(plane);
  SDL_Rect scissor{shapes[from].x0, shapes[from].y0, 0, 0};
  int x1 = shapes[from].x1;
  int y1 = shapes[from].y1;
  for (std::size_t s = from + 1; s < end; s++) {
    scissor.x = std::min(scissor.x, shapes[s].x0);
    scissor.y = std::min(scissor.y, shapes[s].y0);
    x1 = std::max(x1, shapes[s].x1);
    y1 = std::max(y1, shapes[s].y1);
  }
  scissor.w = x1 - scissor.x;
  scissor.h = y1 - scissor.y;
  const std::size_t index = (reads ? kReadingSet : 0) + (!depthTarget ? 0 : object ? 1 : 2);
  SDL_BindGPUGraphicsPipeline(pass, pipelines_.at(index));
  ++work.pipelineBinds;
  SDL_GPUBuffer *buffers[3] = {ops, triangles_, draws_};
  SDL_BindGPUVertexStorageBuffers(pass, 0, buffers, 3);
  SDL_SetGPUScissor(pass, &scissor);
  SDL_DrawGPUPrimitives(pass, 3 * count, 1, 3 * first->first, 0);
  SDL_SetGPUScissor(pass, &whole);
  ++work.draws;
  work.triangles += count;
  return true;
}

} // namespace psx::render
