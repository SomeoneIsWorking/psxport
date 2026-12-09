// record_cover.h — ground cover on the GPU (present::GroundCover): each cover mesh a record draws kept in one storage
// buffer while a plan holds it, the plan's view cells uploaded beside it, and each kShapeCover shape drawn by
// cover.vert inside its record pass.
#pragma once

#include "gpu_work.h"
#include "record_raster_setup.h"
#include "render_device.h"

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace psx::render {

class RecordCover {
public:
  // The fragment variants (writing, reading the target) and depth states a cover draw uses: an Object's over the
  // scene, and a slot draw's (no test, no write). With `fetches`, pipelines draw in passes that read in-pass.
  struct Setup {
    const ShaderCode *writing = nullptr;
    const ShaderCode *reading = nullptr;
    SDL_GPUTextureFormat format = SDL_GPU_TEXTUREFORMAT_INVALID;
    RenderDevice::DepthTarget object;
    RenderDevice::DepthTarget slot;
    bool fetches = false;
  };
  RecordCover(RenderDevice &device, const Setup &setup);
  ~RecordCover();
  RecordCover(const RecordCover &) = delete;
  RecordCover &operator=(const RecordCover &) = delete;
  RecordCover(RecordCover &&) = delete;
  RecordCover &operator=(RecordCover &&) = delete;

  // `plan`'s cover meshes resident and its views' cells uploaded in `cmd`, outside any pass.
  void prepare(SDL_GPUCommandBuffer *cmd, const gpu::RecordRasterPlan &plan, GpuWork &work);
  // The pass's draw of `shape` (kShapeCover), `ops` the plan's op buffer, its scissor `whole` again after it; the
  // pass's pipeline and vertex storage are left for the record shapes after it to bind again.
  void draw(SDL_GPUCommandBuffer *cmd,
            SDL_GPURenderPass *pass,
            const gpu::RecordRasterPlan &plan,
            const gpu::RecordShape &shape,
            bool depthTarget,
            bool reads,
            SDL_GPUBuffer *ops,
            const SDL_Rect &whole,
            GpuWork &work);

private:
  struct Resident {
    std::weak_ptr<const present::GroundCover> cover;
    std::uint32_t first = 0;
  };
  // The triangles' start of each resident cover the plan draws, or a fresh layout of them all.
  [[nodiscard]] std::uint32_t residentFirst(const present::GroundCover *cover) const;

  RenderDevice &device_;
  // Without a depth target, as an Object, in slot order; each writing, then reading.
  std::array<SDL_GPUGraphicsPipeline *, 6> pipelines_{};
  SDL_GPUBuffer *triangles_ = nullptr;
  std::uint32_t triangleCapacity_ = 0;
  std::vector<Resident> residents_;
  SDL_GPUBuffer *cells_ = nullptr;
  std::uint32_t cellCapacity_ = 0;
  SDL_GPUTransferBuffer *upload_ = nullptr;
  std::uint32_t uploadBytes_ = 0;
  // Per plan: each view's first cell in cells_, and each cell's run-wide start (cover.vert's Cells).
  std::vector<std::uint32_t> viewCells_;
  std::vector<std::array<std::uint32_t, 2>> cellWords_;
};

} // namespace psx::render
