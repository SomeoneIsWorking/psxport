// present_sink.h — the window sink, which never waits for the window, and the fullscreen passes into it.
#pragma once
#include "pixel_size.h"
#include "viewport_layout.h"

#include <SDL3/SDL_gpu.h>

#include <lucent/log.h>

#include <span>

namespace psx::render {

// Idle/resume latch over the per-field sink attempts: only the transitions are reported.
struct SinkIdleState {
  long skipped = 0;
  long presented = 0;
  bool idle = false;

  // True when the idle state changed.
  bool observe(bool imageAvailable) {
    if (imageAvailable) {
      presented++;
      if (!idle) {
        return false;
      }
      idle = false;
      return true;
    }
    skipped++;
    if (idle) {
      return false;
    }
    idle = true;
    return true;
  }
};

// The swapchain image. A shown window waits for it: its compositor hands images back each refresh, and a show
// skipped while it still holds one drops that picture. A hidden window never waits, since one nobody maps may never
// get an image back (issue 0236). Null skips this field's sink.
inline SDL_GPUTexture *acquireSink(
    SinkIdleState &state, SDL_GPUCommandBuffer *cmd, SDL_Window *window, bool shown, Uint32 *w, Uint32 *h) {
  SDL_GPUTexture *texture = nullptr;
  const bool acquired = shown ? SDL_WaitAndAcquireGPUSwapchainTexture(cmd, window, &texture, w, h)
                              : SDL_AcquireGPUSwapchainTexture(cmd, window, &texture, w, h);
  const bool available = acquired && texture != nullptr;
  if (state.observe(available)) {
    // A window nobody maps gets an image only now and then, so after the first idle the flips are debug lines.
    if (!available && state.skipped == 1) {
      lucent::info("sinkidle",
                   "sink idle, no swapchain image (presented {}); the guest keeps running; later idle and resume "
                   "transitions are on the sinkidle debug channel; SDL: {}",
                   state.presented,
                   SDL_GetError());
    }
    lucent::debug("sinkidle",
                  "sink {} (skipped {}, presented {})",
                  available ? "resumed" : "idle",
                  state.skipped,
                  state.presented);
  }
  return available ? texture : nullptr;
}

// A render pass into `target`, cleared to opaque black.
inline SDL_GPURenderPass *beginClearedPass(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *target) {
  SDL_GPUColorTargetInfo colour = {};
  colour.texture = target;
  colour.clear_color = SDL_FColor{0, 0, 0, 1};
  colour.load_op = SDL_GPU_LOADOP_CLEAR;
  colour.store_op = SDL_GPU_STOREOP_STORE;
  return SDL_BeginGPURenderPass(cmd, &colour, 1, nullptr);
}

// One fullscreen-triangle draw of `sources` (the pipeline's fragment samplers) into `viewport` of an open pass,
// scissored to `target`.
inline void drawFullscreen(SDL_GPUCommandBuffer *cmd,
                           SDL_GPURenderPass *pass,
                           SDL_GPUGraphicsPipeline *pipeline,
                           std::span<const SDL_GPUTextureSamplerBinding> sources,
                           std::span<const std::byte> uniform,
                           present::PaneRect viewport,
                           present::PixelSize target) {
  SDL_PushGPUFragmentUniformData(cmd, 0, uniform.data(), static_cast<Uint32>(uniform.size()));
  const SDL_GPUViewport area = {static_cast<float>(viewport.x),
                                static_cast<float>(viewport.y),
                                static_cast<float>(viewport.w),
                                static_cast<float>(viewport.h),
                                0.0f,
                                1.0f};
  const SDL_Rect scissor = {0, 0, target.width, target.height};
  SDL_BindGPUGraphicsPipeline(pass, pipeline);
  SDL_SetGPUViewport(pass, &area);
  SDL_SetGPUScissor(pass, &scissor);
  SDL_BindGPUFragmentSamplers(pass, 0, sources.data(), static_cast<Uint32>(sources.size()));
  SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
}

} // namespace psx::render
