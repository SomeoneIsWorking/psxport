// render_device.h — the SDL3 GPU device and its window, plus the samplers, pipelines and transfers every Game
// presenting through it shares. Per-Game targets live on RenderState.
#pragma once
#include "gpu_timer.h"
#include "gpu_work.h"
#include "pixel_size.h"
#include "render_shader.h"
#include "render_window.h"

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace psx::ui {
class RmlUiLibrary;
} // namespace psx::ui

namespace psx::render {

using present::PixelSize;

// The presented-picture format: fixed, whatever the swapchain's format.
inline constexpr SDL_GPUTextureFormat kPresentImageFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

// A download's bytes, mapped until this is destroyed.
class MappedTransfer {
public:
  MappedTransfer() = default;
  MappedTransfer(SDL_GPUDevice *device, SDL_GPUTransferBuffer *buffer);
  ~MappedTransfer();
  MappedTransfer(MappedTransfer &&other) noexcept;
  MappedTransfer &operator=(MappedTransfer &&) = delete;
  MappedTransfer(const MappedTransfer &) = delete;
  MappedTransfer &operator=(const MappedTransfer &) = delete;

  const std::uint8_t *bytes() const {
    return bytes_;
  }
  explicit operator bool() const {
    return bytes_ != nullptr;
  }

private:
  SDL_GPUDevice *device_ = nullptr;
  SDL_GPUTransferBuffer *buffer_ = nullptr;
  const std::uint8_t *bytes_ = nullptr;
};

// Why drawing stopped for the rest of the process.
enum class FaultCause : std::uint8_t {
  Device,        // a submit failed or hung
  DrawListCycle, // the guest's draw list never ends; a console's walk hangs on it
};

class RenderDevice {
public:
  RenderDevice();
  ~RenderDevice();
  RenderDevice(const RenderDevice &) = delete;
  RenderDevice &operator=(const RenderDevice &) = delete;

  // A disabled device presents nothing.
  bool enabled() const {
    return enabled_;
  }
  void disable() {
    enabled_ = false;
  }
  // Is the window mapped for a player? Host input, audio and the default pad recording follow it; presenting does not.
  bool shown() const;
  // The graphics chip and its driver, for a player's report.
  std::string graphicsName() const;
  bool up() const {
    return device_ != nullptr;
  }
  // Window, device, samplers, present pipelines and the RmlUi library. Idempotent; exits when no device can be made.
  void bringUp();
  // The window's drawable; before the window exists, the size it is created at: PSXPORT_PRESENT_SINK in pixels,
  // else kWindowSize in display units.
  PixelSize sinkSize();

  // The host names the window before the first present; null names it generically.
  void setWindowTitle(const char *title) {
    windowTitle_ = title;
  }
  const char *windowTitle() const {
    return windowTitle_;
  }

  SDL_GPUDevice *handle() const {
    return device_;
  }
  // A fragment shader reads its colour target as earlier draws of the same pass left it (Metal framebuffer fetch,
  // Vulkan input attachment), so a draw over them needs no snapshot of the target.
  bool fetchesTarget() const {
    return fetchesTarget_;
  }
  // The in-pass read sees every earlier fragment of the pass; else only the draws before the pass's last
  // SDL_SyncGPUColorTargetRead.
  bool ordersTargetReads() const {
    return ordersTargetReads_;
  }
  const RenderWindow &window() const {
    return window_;
  }
  RenderWindow &window() {
    return window_;
  }
  // The swapchain's format, which the sink pass records into.
  SDL_GPUTextureFormat sinkFormat() const;
  SDL_GPUSampler *nearestSampler() const {
    return nearest_;
  }
  SDL_GPUSampler *linearSampler() const {
    return linear_;
  }
  // VRAM or the record image into the present image, with the display rect, fade and 24bpp decode.
  SDL_GPUGraphicsPipeline *presentPipeline() const {
    return presentPipeline_;
  }
  // An RGBA image scaled by a brightness uniform: into the present image, or into the window.
  SDL_GPUGraphicsPipeline *imagePipeline() const {
    return imagePipeline_;
  }
  SDL_GPUGraphicsPipeline *sinkPipeline() const {
    return sinkPipeline_;
  }
  // presentPipeline() into the window's format: the picture drawn straight to the window in one pass.
  SDL_GPUGraphicsPipeline *sinkPresentPipeline() const {
    return sinkPresentPipeline_;
  }
  // presentPipeline() averaging samples over the texels each pixel covers: a picture drawn downscaled (the clip).
  SDL_GPUGraphicsPipeline *presentBoxPipeline() const {
    return presentBoxPipeline_;
  }
  // A seam-cut, tinted rectangle into the present image (render_pane.h), blended over what is there.
  SDL_GPUGraphicsPipeline *panePipeline() const {
    return panePipeline_;
  }
  // The 1x1 source a solid pane is drawn from.
  SDL_GPUTexture *whiteTexture() const {
    return whiteTexture_;
  }
  ui::RmlUiLibrary &rmlUi() {
    return *rmlUi_;
  }

  SDL_GPUCommandBuffer *acquire();
  // The device faulted (latchFault): nothing it draws reaches the window again.
  bool faulted() const {
    return faulted_;
  }
  // Latches the device off for the rest of the process: work submitted after a fault never retires.
  void latchFault(FaultCause cause, std::string_view where, std::string_view detail);
  // The player's notice that the picture stopped, naming the fault; the process ends after it.
  void reportFaultToPlayer() const;
  // Submit, latching the device off for the rest of the process on the first failure.
  bool submit(SDL_GPUCommandBuffer *cmd, const char *where);
  // Submit and wait with a wall-clock bound; false (and latched) on failure or timeout.
  bool submitAndWait(SDL_GPUCommandBuffer *cmd, const char *where);
  // Submit, returning a fence that retired() polls and release() frees; null on failure, or when submits are timed
  // (the submit already waited).
  SDL_GPUFence *submitFenced(SDL_GPUCommandBuffer *cmd, const char *where);
  // Whether the GPU finished the work before `fence`; a null fence has.
  bool retired(SDL_GPUFence *fence) const;
  // Waits for `fence` with a wall-clock bound; false (and latched) on timeout. A null fence has retired.
  bool awaitRetired(SDL_GPUFence *fence, const char *where);
  // Diagnostic (the `gputime` channel): each submit label's GPU time, from GPU timestamps where the device has them
  // (GpuTimer), else by waiting on every submit, which serializes the CPU and the GPU so pacing under it is not the
  // player's.
  void timeSubmits(bool on) {
    timeSubmits_ = on;
  }
  bool timingSubmits() const {
    return timeSubmits_;
  }
  [[nodiscard]] bool stampsGpuTime() const {
    return timer_->stamps();
  }
  // Under `gputime`, the work recorded into `cmd` since its last label is `label`'s: a timestamp, or a timed submit
  // and a fresh buffer in `cmd`. Labels are static strings.
  void stage(SDL_GPUCommandBuffer *&cmd, const char *label);
  // One present's labels end here; the presents whose times are known, oldest first.
  [[nodiscard]] std::vector<GpuTimer::LabelTimes> endPresentTimes();

  // A depth target's format and the test a pipeline runs against it.
  struct DepthTarget {
    SDL_GPUTextureFormat format = SDL_GPU_TEXTUREFORMAT_INVALID;
    SDL_GPUDepthStencilState state{};
  };
  // A pipeline drawing triangle lists into one colour target, and `depth`'s target when given. Without `input` the
  // vertex stage makes its own vertices. With `readInPass` it draws only in passes begun with read_in_pass.
  SDL_GPUGraphicsPipeline *makePipeline(const ShaderCode &vertex,
                                        const ShaderCode &fragment,
                                        SDL_GPUTextureFormat format,
                                        const SDL_GPUColorTargetBlendState *blend = nullptr,
                                        const SDL_GPUVertexInputState *input = nullptr,
                                        const DepthTarget *depth = nullptr,
                                        bool readInPass = false);
  SDL_GPUTexture *makeTexture(PixelSize size, SDL_GPUTextureFormat format, SDL_GPUTextureUsageFlags usage);
  SDL_GPUTransferBuffer *makeTransferBuffer(SDL_GPUTransferBufferUsage usage, std::uint32_t bytes);
  // Copies `pixels` into `staging` and records their upload into the whole of `texture`.
  void upload(SDL_GPUCommandBuffer *cmd,
              SDL_GPUTransferBuffer *staging,
              std::span<const std::uint8_t> pixels,
              SDL_GPUTexture *texture,
              PixelSize size);
  // Records an upload of `staging`, already filled, into the whole of `texture`.
  void upload(SDL_GPUCommandBuffer *cmd, SDL_GPUTransferBuffer *staging, SDL_GPUTexture *texture, PixelSize size);
  // A sampled RGBA8 texture holding `pixels`, uploaded before any later submit reads it.
  SDL_GPUTexture *makeFilledTexture(PixelSize size, std::span<const std::uint8_t> pixels);
  // Downloads `region` of `texture` into `readback`, waits, and maps it; empty when the GPU refused.
  MappedTransfer
  download(SDL_GPUTexture *texture, const SDL_Rect &region, SDL_GPUTransferBuffer *readback, const char *where);

  void release(SDL_GPUTexture *&texture);
  void release(SDL_GPUTransferBuffer *&buffer);
  void release(SDL_GPUBuffer *&buffer);
  void release(SDL_GPUGraphicsPipeline *&pipeline);
  void release(SDL_GPUFence *&fence);

private:
  // Record the fault for the next process to report.
  void persistFault(const char *where, const char *detail);
  void reportRecordedFault();
  // A submit failed or hung: latch, and record it for the next process.
  void failDevice(const char *where, const char *detail);
  SDL_GPUSampler *makeSampler(SDL_GPUFilter filter);
  // macOS: point SDL at the MoltenVK a package carries.
  static void useBundledMoltenVK();

  bool enabled_ = true;
  bool faulted_ = false;
  bool timeSubmits_ = false;
  std::unique_ptr<GpuTimer> timer_;
  bool waitTimed(SDL_GPUCommandBuffer *cmd, const char *where);
  FaultCause cause_ = FaultCause::Device;
  std::string fault_; // where and detail of the latched fault
  const char *windowTitle_ = nullptr;
  PixelSize creationSize_;
  // PSXPORT_PRESENT_SINK named the drawable in pixels.
  bool namedSink_ = false;
  RenderWindow window_;
  SDL_GPUDevice *device_ = nullptr;
  bool fetchesTarget_ = false;
  bool ordersTargetReads_ = false;
  SDL_GPUSampler *nearest_ = nullptr;
  SDL_GPUSampler *linear_ = nullptr;
  SDL_GPUGraphicsPipeline *presentPipeline_ = nullptr;
  SDL_GPUGraphicsPipeline *imagePipeline_ = nullptr;
  SDL_GPUGraphicsPipeline *sinkPipeline_ = nullptr;
  SDL_GPUGraphicsPipeline *sinkPresentPipeline_ = nullptr;
  SDL_GPUGraphicsPipeline *presentBoxPipeline_ = nullptr;
  SDL_GPUGraphicsPipeline *panePipeline_ = nullptr;
  SDL_GPUTexture *whiteTexture_ = nullptr;
  std::unique_ptr<ui::RmlUiLibrary> rmlUi_;
};

} // namespace psx::render
