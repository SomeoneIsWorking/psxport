// record_cover.h — ground cover on the GPU (present::GroundCover): each cover piece a record draws kept in one storage
// buffer until no record holds it, only the pieces new to it uploaded, the plan's views' cells and each kShapeCover
// shape's draw uploaded beside it, and each run of consecutive kShapeCover shapes drawn by cover.vert inside its record
// pass.
#pragma once

#include "gpu_work.h"
#include "record_raster_setup.h"
#include "render_device.h"

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace psx::render {

class RecordCover {
public:
  // How a run meets the depth buffer.
  enum class Depth : std::uint8_t {
    None,   // no depth target
    Object, // over the scene, leaving its depth
    Slot,   // no test, no write
    Tested, // over an Object amid cover where that is no nearer, leaving none
  };
  static constexpr std::size_t kDepths = 4;
  // The fragment variants (writing, reading the target) and depth states a cover draw uses, one a Depth. With
  // `fetches`, pipelines draw in passes that read in-pass.
  struct Setup {
    const ShaderCode *writing = nullptr;
    const ShaderCode *reading = nullptr;
    SDL_GPUTextureFormat format = SDL_GPU_TEXTUREFORMAT_INVALID;
    RenderDevice::DepthTarget object;
    RenderDevice::DepthTarget slot;
    RenderDevice::DepthTarget tested;
    bool fetches = false;
  };
  RecordCover(RenderDevice &device, const Setup &setup);
  ~RecordCover();
  RecordCover(const RecordCover &) = delete;
  RecordCover &operator=(const RecordCover &) = delete;
  RecordCover(RecordCover &&) = delete;
  RecordCover &operator=(RecordCover &&) = delete;

  // `plan`'s cover pieces resident and its kShapeCover shapes' draws uploaded in `cmd`, outside any pass.
  void prepare(SDL_GPUCommandBuffer *cmd, const gpu::RecordRasterPlan &plan, GpuWork &work);
  // The plan's draws, cover.vert's Target coverDraws.
  [[nodiscard]] std::uint32_t draws() const {
    return static_cast<std::uint32_t>(drawWords_.size());
  }
  // Plane `plane`'s consecutive kShapeCover shapes [from, end) of plan.shapes, one draw scissored to their bounds'
  // union (each bound holds every triangle its run draws), meeting depth as `depth` says. `ops` is the
  // plan's op buffer; the pass's scissor is `whole` again after it. Whether it drew: then its pipeline and vertex
  // storage are left for the record shapes after it to bind again.
  bool draw(SDL_GPURenderPass *pass,
            const gpu::RecordRasterPlan &plan,
            std::size_t plane,
            std::size_t from,
            std::size_t end,
            Depth depth,
            bool reads,
            SDL_GPUBuffer *ops,
            const SDL_Rect &whole,
            GpuWork &work) const;

  // cover.vert's CoverDraws draw (kCoverDrawWords 16-byte words).
  struct Draw {
    std::array<std::array<float, 4>, 3> rows{}; // the view's camera: view = rows . world + w
    std::array<float, 4> view{};                // focal, centre (drawing coordinates), nearest
    std::array<float, 4> eye{};                 // world, reach
    std::array<float, 4> map{};                 // target pixel = drawing coordinate * x + (y, z); depth nearer by w
    float nearDepth = 0.0F;                     // the run's first-corner view depths [near, far)
    float farDepth = 0.0F;
    std::uint32_t firstCell = 0; // its first cell in the uploaded cells, and how many
    std::uint32_t cells = 0;
    std::uint32_t op = 0; // its first texture group's op
    std::uint32_t mapping = 0;
    std::uint32_t first = 0; // its first candidate triangle, cover-wide
    std::uint32_t unused = 0;
    std::array<float, 4> wind{};
    std::array<float, 4> bend{};
    std::array<std::array<float, 4>, present::kCoverFeet> feet{};
  };
  static_assert(sizeof(Draw) == static_cast<std::size_t>(gpu::kCoverDrawWords) * 16, "cover.vert's CoverDraws");

private:
  // A piece in the buffer: its triangles start at `first`.
  struct Resident {
    std::weak_ptr<const present::GroundCover> cover;
    std::uint32_t first = 0;
  };
  // A plane's kShapeCover shape: its index in plan.shapes, its first candidate triangle cover-wide and how many.
  struct Placed {
    std::uint32_t shape = 0;
    std::uint32_t first = 0;
    std::uint32_t count = 0;
  };
  // The pieces of `plan` the buffer does not hold, keyed in residents_ and listed in laid_; their triangles.
  std::uint32_t claim(const gpu::RecordRasterPlan &plan);

  RenderDevice &device_;
  // By Depth, writing, then reading.
  std::array<SDL_GPUGraphicsPipeline *, 2 * kDepths> pipelines_{};
  SDL_GPUBuffer *triangles_ = nullptr;
  std::uint32_t triangleCapacity_ = 0;
  // The pieces the buffer holds, by piece; triangles past `laidEnd_` are free.
  std::unordered_map<const present::GroundCover *, Resident> residents_;
  std::uint32_t laidEnd_ = 0;
  std::vector<std::shared_ptr<const present::GroundCover>> laid_;
  SDL_GPUBuffer *draws_ = nullptr;
  std::uint32_t drawCapacity_ = 0;
  SDL_GPUTransferBuffer *upload_ = nullptr;
  std::uint32_t uploadBytes_ = 0;
  // Per plan: each view's first cell, each cell's first triangle and view-wide start (two a CoverDraws word), each
  // shape's draw, and each plane's placed shapes in shape order.
  std::vector<std::uint32_t> viewCells_;
  std::vector<std::array<std::uint32_t, 2>> cellWords_;
  std::vector<Draw> drawWords_;
  std::array<std::vector<Placed>, gpu::kRecordPlanes> placed_;
};

} // namespace psx::render
