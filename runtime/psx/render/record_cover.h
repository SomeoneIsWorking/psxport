// record_cover.h — ground cover on the GPU (present::GroundCover): a level's tufts in one storage buffer until no
// record holds them, and each kShapeCover shape's view drawn by cover.vert inside its record pass, its runs of tufts
// one indirect instanced draw.
#pragma once

#include "gpu_work.h"
#include "record_raster_setup.h"
#include "render_device.h"

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace psx::render {

class RecordCover {
public:
  // The fragment variant it draws with, how it meets the depth buffer, and whether its passes read in-pass.
  struct Setup {
    const ShaderCode *fragment = nullptr;
    SDL_GPUTextureFormat format = SDL_GPU_TEXTUREFORMAT_INVALID;
    RenderDevice::DepthTarget depth;
    bool fetches = false;
  };
  RecordCover(RenderDevice &device, const Setup &setup);
  ~RecordCover();
  RecordCover(const RecordCover &) = delete;
  RecordCover &operator=(const RecordCover &) = delete;
  RecordCover(RecordCover &&) = delete;
  RecordCover &operator=(RecordCover &&) = delete;

  // `plan`'s covers resident and its views' runs uploaded in `cmd`, outside any pass.
  void prepare(SDL_GPUCommandBuffer *cmd, const gpu::RecordRasterPlan &plan, GpuWork &work);
  // The kShapeCover shape `shape`, scissored to its rect; the pass's scissor is `whole` again after it, and its
  // pipeline and vertex storage are left for the record shapes after it to bind again. `ops` is the plan's op buffer.
  void draw(SDL_GPUCommandBuffer *cmd,
            SDL_GPURenderPass *pass,
            const gpu::RecordRasterPlan &plan,
            const gpu::RecordShape &shape,
            SDL_GPUBuffer *ops,
            const SDL_Rect &whole,
            GpuWork &work) const;

private:
  struct Resident {
    std::weak_ptr<const present::GroundCover> cover;
    SDL_GPUBuffer *tufts = nullptr;
  };
  // A plan's view: its cover's buffer, and its runs in the indirect buffer.
  struct Placed {
    SDL_GPUBuffer *tufts = nullptr;
    std::uint32_t firstRun = 0;
    std::uint32_t runs = 0;
    std::uint64_t triangles = 0;
  };
  // The buffer of `cover`, uploaded in `copy` when new.
  SDL_GPUBuffer *reside(SDL_GPUCopyPass *copy, const std::shared_ptr<const present::GroundCover> &cover, GpuWork &work);

  RenderDevice &device_;
  SDL_GPUGraphicsPipeline *pipeline_ = nullptr;
  std::vector<Resident> residents_;
  SDL_GPUBuffer *runs_ = nullptr;
  std::uint32_t runBytes_ = 0;
  SDL_GPUTransferBuffer *upload_ = nullptr;
  std::uint32_t uploadBytes_ = 0;
  // Per plan: its views in RecordRasterPlan::covers order, and their runs.
  std::vector<Placed> placed_;
  std::vector<SDL_GPUIndirectDrawCommand> commands_;
};

} // namespace psx::render
