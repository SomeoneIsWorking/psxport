// present_clip.h — PresentClip: the last second of a Game's window presents, kept downscaled on the GPU for a
// bug report's motion clip. Fixed size (about 55 MB), allocated at the first present; recording a present is one GPU
// blit. Off (PSXPORT_BUG_REPORT_CLIP=0) it holds nothing and costs nothing.
#pragma once
#include "pixel_size.h"
#include "viewport_layout.h"

#include <SDL3/SDL_gpu.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace psx::render {

class ReadbackQueue;
class RenderDevice;
using present::PixelSize;

class PresentClip {
public:
  // About one second of presents at 60 Hz, at 640x360.
  inline static constexpr int kFrames = 60;
  inline static constexpr PixelSize kSize{640, 360};

  PresentClip(RenderDevice &device, bool enabled) : device_(device), enabled_(enabled) {}
  ~PresentClip();
  PresentClip(const PresentClip &) = delete;
  PresentClip &operator=(const PresentClip &) = delete;

  // `image` (`size`) as the newest frame, letterboxed into the clip; recorded into `cmd`.
  void record(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *image, PixelSize size);
  // A picture never built into an image as the newest frame: `pipeline` draws `source` with `uniform` where it sits
  // (`viewport`) in a `size` picture, letterboxed into the clip on opaque black.
  void recordDrawn(SDL_GPUCommandBuffer *cmd,
                   SDL_GPUGraphicsPipeline *pipeline,
                   std::span<const SDL_GPUTextureSamplerBinding> sources,
                   std::span<const std::byte> uniform,
                   present::PaneRect viewport,
                   PixelSize size);
  // The held frames oldest first as an animated PNG at `path`; false when none are held or the write failed.
  bool write(const char *path);
  // The held frames oldest first on their way to `queue`, without waiting: beginCopy() names them and says how long
  // each showed, in ms (empty when none are held), then copyPiece() sends the next few, false once all are sent. At
  // least a piece between two presents, so no frame is recorded over before it is sent.
  std::vector<std::uint16_t> beginCopy();
  bool copyPiece(ReadbackQueue &queue);

private:
  // The frame array, made at the first frame; false when it could not be.
  bool ensureFrames();
  void advance();
  int oldest() const {
    return (next_ - held_ + kFrames) % kFrames;
  }
  std::vector<std::uint16_t> delaysMs() const;

  RenderDevice &device_;
  bool enabled_ = false;
  SDL_GPUTexture *frames_ = nullptr; // a 2D array, one layer per frame
  int next_ = 0;
  int held_ = 0;
  int copyAt_ = 0; // the next frame to send, and how many are left
  int copyLeft_ = 0;
  std::array<std::chrono::steady_clock::time_point, kFrames> times_{};
};

} // namespace psx::render
