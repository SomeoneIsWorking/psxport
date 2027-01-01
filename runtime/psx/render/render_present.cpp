// render_present.cpp — one Game's present: build the display picture (the record image on RenderPath::Record, the
// device's VRAM on Device and for a 24bpp display, or a host picture), then show it in the window. A display present
// to the window is drawn from its source straight into the swapchain image at show, in one pass; a pane, a host
// picture, or a picture something reads back is built into the present image first. The leg decides only whether
// the built picture reaches a window (present_plan.h).
#include "config_vars.h"
#include "core.h"
#include "fs_util.h"
#include "game.h"
#include "gpu_device.h"
#include "guest_widescreen_projection.h"
#include "host_clock.h"
#include "present_plan.h"
#include "render_device.h"
#include "render_state.h"
#include "rmlui_library.h"
#include "rmlui_render_gpu.h"
#include "touch_pad.h"
#include "touch_painter.h"

#include <lucent/log.h>

#include <SDL3/SDL.h>
#include <SDL3/SDL_gpu.h>

#include <array>
#include <chrono>
#include <cstdio>
#include <optional>

namespace psx::render {
namespace {

// present.frag's `PC { ivec4 disp; ivec4 fade; ivec4 fmt; ivec4 cols; }`.
struct PresentUniform {
  std::int32_t disp[4];
  std::int32_t fade[4];
  std::int32_t fmt[4];
  std::int32_t cols[4];
  std::int32_t inner[4];
};

// image.frag's `PC { vec4 fade; vec4 source; }`: brightness in fade[0], 1 when the picture's own fade was applied
// when it was built; the sampled part of the image as uv origin and size.
struct ImageUniform {
  float brightness[4];
  float source[4] = {0.0f, 0.0f, 1.0f, 1.0f};
};

template <typename T> std::span<const std::byte> bytesOf(const T &value) {
  return std::as_bytes(std::span<const T, 1>(&value, 1));
}

PresentUniform presentUniform(const present::PresentPlan &plan) {
  PresentUniform uniform{};
  for (int i = 0; i < 4; i++) {
    uniform.disp[i] = plan.disp[i];
    uniform.fade[i] = plan.fade[i];
    uniform.fmt[i] = plan.fmt[i];
    uniform.cols[i] = plan.cols[i];
    uniform.inner[i] = plan.inner[i];
  }
  return uniform;
}

// present.frag's samplers: the picture, and the VRAM image holding a margin canvas's buffer columns (the picture again
// when it has none).
std::array<SDL_GPUTextureSamplerBinding, 2>
presentSamplers(SDL_GPUTexture *source, SDL_GPUTexture *interior, SDL_GPUSampler *nearest) {
  return {{{source, nearest}, {interior != nullptr ? interior : source, nearest}}};
}

std::array<SDL_GPUTextureSamplerBinding, 1> imageSampler(SDL_GPUTexture *image, SDL_GPUSampler *sampler) {
  return {{{image, sampler}}};
}

} // namespace

RenderState::RenderState(Game &game, RenderDevice &device)
    : game_(game), device_(device), clip_(device, psx::config::bug_report_clip()), readbacks_(device) {}

RenderState::~RenderState() {
  worker_.settle();
  if (!device_.up()) {
    return;
  }
  record_.reset();
  for (SDL_GPUFence *&fence : presentFences_) {
    device_.release(fence);
  }
  for (SDL_GPUTexture **texture : {&vramTexture_, &hostImage_, &presentImage_, &screenImage_}) {
    device_.release(*texture);
  }
  for (SDL_GPUTransferBuffer **buffer : {&vramUpload_, &hostUpload_, &screenReadback_}) {
    device_.release(*buffer);
  }
}

PixelSize RenderState::presentImageSize() const {
  return device_.sinkSize();
}

void RenderState::bringUp() {
  device_.bringUp();
  if (overlayBound_) {
    return;
  }
  overlayBound_ = true;
  game_.rml_overlay.init(device_.rmlUi(), device_.sinkSize());
}

void RenderState::ensureVramTexture() {
  if (vramTexture_ != nullptr) {
    return;
  }
  // R8G8: SDL_GPU forbids sampling integer formats, so the 1555 word rides as two bytes.
  vramTexture_ = device_.makeTexture(
      {gpu::kVramWidth, gpu::kVramHeight}, SDL_GPU_TEXTUREFORMAT_R8G8_UNORM, SDL_GPU_TEXTUREUSAGE_SAMPLER);
  vramUpload_ = device_.makeTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, gpu::kVramWidth * gpu::kVramHeight * 2);
}

void RenderState::uploadDeviceVram(SDL_GPUCommandBuffer *cmd, std::span<const std::uint16_t> vram) {
  ensureVramTexture();
  const auto bytes = std::as_bytes(vram);
  device_.upload(cmd,
                 vramUpload_,
                 {reinterpret_cast<const std::uint8_t *>(bytes.data()), bytes.size()},
                 vramTexture_,
                 {gpu::kVramWidth, gpu::kVramHeight});
}

void RenderState::ensurePresentImage(PixelSize size) {
  if (size.width <= 0 || size.height <= 0 || (presentImage_ != nullptr && presentImageSize_ == size)) {
    return;
  }
  device_.release(presentImage_);
  presentImage_ =
      device_.makeTexture(size, kPresentImageFormat, SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
  presentImageSize_ = size;
  lucent::info("render", "present image {}x{}", size.width, size.height);
}

void RenderState::ensureHostImage(PixelSize size) {
  if (hostImage_ != nullptr && hostImageSize_ == size) {
    return;
  }
  device_.release(hostImage_);
  device_.release(hostUpload_);
  hostImage_ = device_.makeTexture(size, kPresentImageFormat, SDL_GPU_TEXTUREUSAGE_SAMPLER);
  hostUpload_ = device_.makeTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
                                           static_cast<std::uint32_t>(size.width) * size.height * 4);
  hostImageSize_ = size;
}

// The plan's inputs out of renderer state; planPresent() stays the pure decision.
present::PresentInputs
RenderState::presentInputs(gpu::VramRect display, int nativeWidth, present::ScanoutWindow window) {
  present::PresentInputs in{};
  const PixelSize image = presentImageSize();
  in.sink_w = image.width;
  in.sink_h = image.height;
  in.sx = display.x;
  in.sy = display.y;
  in.disp_w = display.width;
  in.disp_h = display.height;
  // The game's own 4:3 width before widening: what keeps a native frame of any width at 4:3.
  in.native_w = nativeWidth;
  // A picture the title says covers only the native width is sampled over those columns alone.
  if (game_.runtime.guestPictureIsNativeWidth(game_)) {
    in.content_w = in.native_w;
  }
  const gpu::DisplayArea area = game_.core.gpuDevice().displayArea();
  in.disp_rgb24 = area.depth24 ? 1 : 0;
  in.blanked = area.enabled ? 0 : 1;
  in.window_h = window.lines;
  in.window_top = window.top;
  in.screen_h = window.screenLines;
  return in;
}

void RenderState::buildDisplay(gpu::VramRect display, present::ScanoutWindow window) {
  settle();
  if (!device_.enabled()) {
    return;
  }
  bringUp();
  latchDisplay(display);
  const Core &core = game_.core;
  // A 24bpp scanout is VRAM bytes at the display's own width; only the record picture widens.
  const bool wide = present::widePresentation(core) && !game_.core.gpuDevice().displayArea().depth24;
  const int width = present::presentDisplayWidth(wide, present::widePresentationWidth(core), display.width);
  lastDisplay_ = {display.x, display.y, width, display.height};
  if (dropsInBetween()) {
    return;
  }
  const present::PresentInputs inputs = presentInputs(lastDisplay_, display.width, window);
  const std::optional<RecordBuild> record = recordBuild(inputs);
  // The device picture uploads the guest's VRAM, and timed submits and captures bracket the build on this thread.
  if (!record || device_.timingSubmits() || renderDoc_.armed()) {
    buildPresent(inputs, record);
    settle();
    return;
  }
  worker_.run(
      [this, inputs, record] {
        buildPresent(inputs, record);
      },
      game_.perf.counting() ? std::optional(game_.perf.clock().unit()) : std::nullopt);
}

void RenderState::buildPresent(present::PresentInputs inputs, const std::optional<RecordBuild> &record) {
  const double startedMs = psx::platform::hostNowMs();
  renderDoc_.begin(presentSerial_ + 1);
  SDL_GPUCommandBuffer *cmd = device_.acquire();
  sourceOrigin_ = gpu::VramPoint{0, 0};
  presentsRecord_ = false;
  if (record) {
    presentRecord(*record, inputs);
  }
  if (!presentsRecord_) {
    uploadDeviceVram(cmd, game_.core.gpuDevice().vram().all());
  }
  const present::PresentPlan plan = present::planPresent(inputs);
  lucent::debug("present",
                "sink {}x{} src_ires={} rgb24={} disp={},{},{},{} viewport={},{},{},{}",
                plan.sink_w,
                plan.sink_h,
                plan.src_ires,
                plan.fmt[0],
                plan.disp[0],
                plan.disp[1],
                plan.disp[2],
                plan.disp[3],
                plan.viewport.x,
                plan.viewport.y,
                plan.viewport.w,
                plan.viewport.h);
  placement_.reset();
  if (plan.build && sourceOrigin_) {
    placement_ = present::placePlan(inputs, plan, sourceOrigin_->x, sourceOrigin_->y);
  }
  if (plan.build) {
    ensureVramTexture();
    SDL_GPUTexture *source = presentsRecord_ ? record_->presented().texture : vramTexture_;
    SDL_GPUTexture *interior = presentsRecord_ ? record_->presented().interior : nullptr;
    direct_ = DirectPicture{plan, source, interior};
    const PresentUniform uniform = presentUniform(plan);
    clip_.recordDrawn(cmd,
                      device_.presentBoxPipeline(),
                      presentSamplers(source, interior, device_.nearestSampler()),
                      bytesOf(uniform),
                      plan.viewport,
                      {plan.sink_w, plan.sink_h});
  }
  submitPresent(cmd, "present build");
  olderBuildFence_ = newestBuildFence_;
  newestBuildFence_ = newestPresentFence_;
  const double submittedMs = psx::platform::hostNowMs();
  builtInMs_ = submittedMs - startedMs;
  lucent::debug("present", "build handed to the GPU at={:.3f}ms after {:.3f}ms", submittedMs, submittedMs - startedMs);
  renderDoc_.end();
  finishBuild(plan.build);
}

// A shown window whose GPU has not finished the present before the last one is falling behind. Drawing a present it
// cannot show only pushes it further behind, so an in-between (drawn on copies, leaving the chain where it is) is
// dropped; a present that brings the chain forward is always drawn. The last present's own build says nothing: the
// render thread hands it over late in a frame of many draws, so a GPU with time to spare may have only just begun it
// (issue 0349). The build's fence counts, never the show's: a show submit waits for the display to hand its image over,
// which a driver may do only at a refresh, with the GPU idle (issue 0278). A tool's unmapped window drops nothing, so
// its captures stay exact; it counts what a shown one would drop.
bool RenderState::dropsInBetween() {
  if (!recordPresents()) {
    return false;
  }
  if (game_.presentation.composedRecord() == nullptr || game_.presentation.composedAdvances()) {
    return false;
  }
  const bool behind = olderBuildFence_ && !device_.retired(presentFences_[*olderBuildFence_]);
  lucent::debug("present",
                "in-between asked at={:.3f}ms last_drawn={} behind={}",
                psx::platform::hostNowMs(),
                newestBuildFence_ && device_.retired(presentFences_[*newestBuildFence_]) ? 1 : 0,
                behind ? 1 : 0);
  if (!behind) {
    return false;
  }
  game_.perf.inBetweenDropped();
  return device_.window().shown();
}

void RenderState::submitPresent(SDL_GPUCommandBuffer *cmd, const char *where) {
  const std::size_t slot = (newestPresentFence_ + 1) % presentFences_.size();
  for (std::optional<std::size_t> *build : {&newestBuildFence_, &olderBuildFence_}) {
    if (*build == slot) {
      build->reset();
    }
  }
  device_.awaitRetired(presentFences_[slot], where);
  device_.release(presentFences_[slot]);
  presentFences_[slot] = device_.submitFenced(cmd, where);
  newestPresentFence_ = slot;
}

void RenderState::finishBuild(bool built) {
  ++presentSerial_;
  showPending_ = built;
}

void RenderState::settle() const {
  game_.perf.renderThreadWork(worker_.settle());
  if (built_) {
    game_.perf.presentWork(builtWork_);
    built_ = false;
  }
  game_.perf.builtIn(builtInMs_);
  builtInMs_ = 0.0;
}

void RenderState::show() {
  settle();
  if (!showPending_) {
    return;
  }
  showPending_ = false;
  if (hostShown_) {
    buildDirectImage();
    hostShown_();
    return;
  }
  showPresentImage(device_.acquire());
}

void RenderState::drawPresentImage(SDL_GPUCommandBuffer *cmd,
                                   const present::PresentPlan &plan,
                                   SDL_GPUTexture *source,
                                   SDL_GPUTexture *interior) {
  ensurePresentImage({plan.sink_w, plan.sink_h});
  const PresentUniform uniform = presentUniform(plan);
  SDL_GPURenderPass *pass = beginClearedPass(cmd, presentImage_);
  drawFullscreen(cmd,
                 pass,
                 device_.presentPipeline(),
                 presentSamplers(source, interior, device_.nearestSampler()),
                 bytesOf(uniform),
                 plan.viewport,
                 presentImageSize_);
  SDL_EndGPURenderPass(pass);
}

void RenderState::buildDirectImage() {
  if (!direct_) {
    return;
  }
  const DirectPicture picture = *direct_;
  direct_.reset();
  if (!device_.enabled() || !device_.up()) {
    return;
  }
  SDL_GPUCommandBuffer *cmd = device_.acquire();
  drawPresentImage(cmd, picture.plan, picture.source, picture.interior);
  device_.submit(cmd, "present image");
}

void RenderState::clipPresent(SDL_GPUCommandBuffer *cmd) {
  clip_.record(cmd, presentImage_, presentImageSize_);
}

// The sink: the finished picture into the window, letterboxed, with the overlay on top.
void RenderState::showPresentImage(SDL_GPUCommandBuffer *cmd) {
  Uint32 width = 0;
  Uint32 height = 0;
  SDL_GPUTexture *swapchain =
      acquireSink(sink_, cmd, device_.window().window(), device_.window().shown(), &width, &height);
  if (swapchain != nullptr) {
    recordScreen(cmd, swapchain, {static_cast<int>(width), static_cast<int>(height)});
  }
  // The present's GPU work ends here now that its picture is drawn at show (dropsInBetween()).
  submitPresent(cmd, "show");
  filmScreen();
  // GPU time is charged whether or not the window gave an image: an unmapped window on macOS never does, and
  // agent meter runs are hidden, so returning early here left `gputime` silently empty there.
  if (device_.timingSubmits()) {
    for (const GpuTimer::LabelTimes &times : device_.endPresentTimes()) {
      game_.perf.presentGpuTime(times, device_.stampsGpuTime());
    }
  }
  device_.timeSubmits(game_.perf.counting() && static_cast<bool>(gpuTime_));
  if (swapchain != nullptr) {
    game_.perf.presented(std::chrono::steady_clock::now(), device_.window().refreshPeriodMs());
  }
  takeHostEvents();
}

// The player's input since the last present, and any window change it asked for.
void RenderState::takeHostEvents() {
  game_.hostInput.drainEvents();
  device_.window().followFullscreen();
}

void RenderState::recordScreen(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *target, PixelSize size) {
  // A window resized since the build letterboxes the built image, never stretching the picture.
  if (direct_ && (direct_->plan.sink_w != size.width || direct_->plan.sink_h != size.height)) {
    buildDirectImage();
  }
  SDL_GPURenderPass *pass = beginClearedPass(cmd, target);
  if (direct_) {
    // One pass: the picture from its source into the window, as the present image would hold it.
    const PresentUniform uniform = presentUniform(direct_->plan);
    drawFullscreen(cmd,
                   pass,
                   device_.sinkPresentPipeline(),
                   presentSamplers(direct_->source, direct_->interior, device_.nearestSampler()),
                   bytesOf(uniform),
                   direct_->plan.viewport,
                   size);
  } else if (presentImage_ != nullptr) {
    // Letterbox, never stretch: a resize can leave the built image a different shape from the window.
    drawFullscreen(cmd,
                   pass,
                   device_.sinkPipeline(),
                   imageSampler(presentImage_, device_.nearestSampler()),
                   bytesOf(ImageUniform{{1.0f, 0.0f, 0.0f, 0.0f}}),
                   present::letterbox(presentImageSize_.width, presentImageSize_.height, size.width, size.height),
                   size);
  }
  game_.rml_overlay.recordGpu(cmd, pass, size.width, size.height);
  input::TouchPad &touchPad = game_.hostInput.touchPad();
  touchPad.layOut(device_.window().window(), size.width, size.height);
  if (touchPad.visible()) {
    RmlRenderInterfaceGpu &renderer = device_.rmlUi().renderer();
    renderer.BeginFrame(cmd, pass, size.width, size.height);
    touchPad.draw(device_.rmlUi().touchPainter());
    renderer.EndFrame();
  }
  SDL_EndGPURenderPass(pass);
}

void RenderState::repaint() {
  settle();
  if (!device_.enabled() || !device_.up()) {
    return;
  }
  showPresentImage(device_.acquire());
}

void RenderState::buildHostImage(SDL_GPUCommandBuffer *cmd, float fade) {
  direct_.reset();
  ensurePresentImage(presentImageSize());
  const present::PictureFit fit = present::fitPicture(
      4, 3, hostImageSize_.width, hostImageSize_.height, presentImageSize_.width, presentImageSize_.height);
  const auto width = static_cast<float>(hostImageSize_.width);
  const auto height = static_cast<float>(hostImageSize_.height);
  SDL_GPURenderPass *pass = beginClearedPass(cmd, presentImage_);
  drawFullscreen(cmd,
                 pass,
                 device_.imagePipeline(),
                 imageSampler(hostImage_, device_.linearSampler()),
                 bytesOf(ImageUniform{{fade, 0.0f, 0.0f, 0.0f},
                                      {static_cast<float>(fit.source.x) / width,
                                       static_cast<float>(fit.source.y) / height,
                                       static_cast<float>(fit.source.w) / width,
                                       static_cast<float>(fit.source.h) / height}}),
                 fit.viewport,
                 presentImageSize_);
  SDL_EndGPURenderPass(pass);
  clipPresent(cmd);
}

void RenderState::buildImage(const std::uint8_t *rgba, PixelSize size, float fade) {
  settle();
  if (!device_.enabled() || size.width <= 0 || size.height <= 0) {
    return;
  }
  bringUp();
  placement_.reset();
  ensureHostImage(size);
  SDL_GPUCommandBuffer *cmd = device_.acquire();
  device_.upload(cmd, hostUpload_, {rgba, static_cast<std::size_t>(size.width) * size.height * 4}, hostImage_, size);
  buildHostImage(cmd, std::clamp(fade, 0.0f, 1.0f));
  device_.submit(cmd, "host image build");
  finishBuild(true);
}

void RenderState::preseqArm(int count, const char *dir) {
  std::snprintf(preseqDir_, sizeof preseqDir_, "%s", dir);
  char path[sizeof preseqDir_ + 16];
  std::snprintf(path, sizeof path, "%s/p0000.ppm", preseqDir_);
  if (!Fs::ensureParentDirs(path)) {
    lucent::error("preseq", "cannot create the parent directory of {}, capture not armed", path);
    preseqLeft_ = 0;
    return;
  }
  preseqIndex_ = 0;
  preseqLeft_ = count;
}

// Runs after every present, real or in-between.
void RenderState::preseqCapture() {
  if (preseqLeft_ <= 0) {
    return;
  }
  char path[192];
  std::snprintf(path, sizeof path, "%s/p%04d.ppm", preseqDir_, preseqIndex_++);
  shot(path);
  if (--preseqLeft_ == 0) {
    lucent::info("preseq", "done: {} frames -> {}", preseqIndex_, preseqDir_);
  }
}

} // namespace psx::render
