// record_present.cpp — RenderPath::Record's picture: the current frame record through RecordRasterizer.
#include "core.h"
#include "display_presenter.h"
#include "game.h"
#include "gpu_device.h"
#include "guest_widescreen_projection.h"
#include "image_writer.h"
#include "present_plan.h"
#include "record_geometry.h"
#include "render.h"
#include "render_device.h"
#include "render_state.h"
#include "vram_pixel.h"

#include <lucent/log.h>

#include <cmath>
#include <numbers>
#include <optional>
#include <span>
#include <vector>

namespace psx::render {

bool RenderState::recordPresents() const {
  Core &core = game_.core;
  // 24bpp scanout reads VRAM bytes, which the scaled image does not hold; the device picture stands.
  return core.rsub.mode.path() == present::RenderPath::Record && !core.gpuDevice().displayArea().depth24;
}

void RenderState::latchDisplay(gpu::VramRect display) {
  if (!recordPresents()) {
    return;
  }
  const gpu::RecordRect shown = gpu::clampedVramRect(display);
  present::latchRecordDisplay(game_.core, {shown.x1 - shown.x0, shown.y1 - shown.y0});
}

std::vector<CanvasWindows> RenderState::canvasWindows() const {
  settle();
  if (restored_) {
    return restored_->canvases;
  }
  return record_ ? record_->canvasWindows() : std::vector<CanvasWindows>{};
}

void RenderState::latchRestoredDisplay() {
  settle();
  latchDisplay(present::DisplayPresenter::presentedRect(game_.core));
}

void RenderState::restoreRecords(std::vector<CanvasWindows> canvases,
                                 std::vector<present::FrameRecord> records,
                                 std::vector<std::uint16_t> vram) {
  settle();
  if (record_) {
    // A picture still drawn from a canvas is kept as an image before the canvas is replaced.
    buildDirectImage();
    record_->restore(std::move(canvases), std::move(records), std::move(vram));
    return;
  }
  restored_ = RestoredPicture{std::move(canvases), std::move(records), std::move(vram)};
}

void RenderState::takeRestored() {
  if (!record_) {
    record_ = std::make_unique<RecordRasterizer>(device_);
  }
  if (restored_) {
    record_->restore(std::move(restored_->canvases), std::move(restored_->records), std::move(restored_->vram));
    restored_.reset();
  }
}

void RenderState::catchUp(const present::FrameRecord &record) {
  settle();
  // Frames sealed unshown after a load (a movie, 24bpp included) follow the loaded records' redraw.
  if ((restored_ || (record_ && record_->restorePending())) && device_.enabled() &&
      game_.core.rsub.mode.path() == present::RenderPath::Record) {
    redrawLoaded();
  }
  if (!record_ || !device_.enabled() || !record_->behind(record)) {
    return;
  }
  lucent::debug("recordcheck", "record {} reached the image without a present", record.sequence());
  snapshotDepth();
  record_->useReplacements(&game_.textureReplacements);
  SDL_GPUCommandBuffer *cmd = device_.acquire();
  record_->catchUp(cmd, record);
  device_.submit(cmd, "record catch-up");
}

void RenderState::redrawRestored() {
  if (device_.enabled() && recordPresents()) {
    redrawLoaded();
  }
}

void RenderState::redrawLoaded() {
  if (restored_) {
    takeRestored();
  }
  if (!record_) {
    return;
  }
  snapshotDepth();
  record_->useReplacements(&game_.textureReplacements);
  SDL_GPUCommandBuffer *cmd = device_.acquire();
  record_->redrawRestored(cmd,
                          videoStatus(game_.core).ires,
                          recordView(gpu::clampedVramRect(present::DisplayPresenter::presentedRect(game_.core))));
  device_.submit(cmd, "record restore");
}

RecordView RenderState::recordView(const gpu::RecordRect &display) const {
  const present::GuestProjectionPlan &plan = game_.core.game->guestDisplay.plan();
  // Either side may take the whole widening, so a canvas reaches twice the symmetric margin.
  return {display, plan.widescreen() ? 2 * plan.presentationHorizontalMargin : 0, plan.crop};
}

bool RenderState::resolve(gpu::VramRect rect, const present::FrameRecord *inProgress, std::span<std::uint16_t> out) {
  settle();
  const present::FrameRecord &sealed = game_.presentation.currentRecord();
  // A read between a state load and the next present: the loaded records reach the image first.
  redrawRestored();
  catchUp(sealed);
  if (!record_ || !record_->holds(sealed)) {
    lucent::debug("vram",
                  "{}x{} at {},{} read drawn pixels before the record image holds record {}",
                  rect.width,
                  rect.height,
                  rect.x,
                  rect.y,
                  sealed.sequence());
    return false;
  }
  if (inProgress != nullptr && !inProgress->complete()) {
    lucent::debug("vram",
                  "{}x{} at {},{} read pixels the record a state load interrupted drew",
                  rect.width,
                  rect.height,
                  rect.x,
                  rect.y);
    return false;
  }
  snapshotDepth();
  SDL_GPUCommandBuffer *cmd = device_.acquire();
  return record_->readNative(cmd, rect, inProgress, out);
}

std::optional<RenderState::RecordBuild> RenderState::recordBuild(const present::PresentInputs &inputs) {
  Core &core = game_.core;
  if (!recordPresents()) {
    return std::nullopt;
  }
  takeRestored();
  RecordBuild build;
  build.scale = videoStatus(core).ires;
  build.view = recordView(gpu::clampedVramRect({inputs.sx, inputs.sy, inputs.native_w, inputs.disp_h}));
  build.record = &game_.presentation.currentRecord();
  build.composed = game_.presentation.composedRecord();
  build.advances = game_.presentation.composedAdvances();
  build.depth = game_.mods.depth != 0;
  build.perspective = game_.mods.perspective != 0;
  build.smooth = {.on = game_.mods.smoothGeometry != 0,
                  .creaseCos = static_cast<float>(
                      std::cos(static_cast<double>(game_.mods.smoothCrease) * std::numbers::pi / 180.0)),
                  .world = &buildDepth_};
  // Vertex places are kept only while presents draw them: above native scale, testing depth or smoothing.
  core.vertexPlaces.track(build.depth || build.scale > 1 || build.smooth.on);
  build.outline = game_.outlineText.atlas();
  if (build.outline != nullptr) {
    build.faces = present::buttonFaceColours(*build.outline, game_.hostInput.glyphs());
  }
  build.countPixels = game_.perf.counting();
  recordFade_[0] = inputs.fade_mode;
  recordFade_[1] = inputs.fade_r;
  recordFade_[2] = inputs.fade_g;
  recordFade_[3] = inputs.fade_b;
  recordBlanked_ = inputs.blanked != 0;
  // The device's VRAM only for a build that seeds the image: the next logic frame writes it while the build runs.
  buildVram_.clear();
  if (!record_->reaches(*build.record)) {
    const std::span<const std::uint16_t> vram = core.gpuDevice().writtenVram().all();
    buildVram_.assign(vram.begin(), vram.end());
  }
  snapshotDepth();
  return build;
}

void RenderState::snapshotDepth() {
  buildDepth_ = game_.core.depthTest;
  buildShadows_ = game_.core.shadowScenes;
  buildCovers_ = game_.core.coverViews;
}

void RenderState::presentRecord(const RecordBuild &build, present::PresentInputs &inputs) {
  record_->useOutline(build.outline, build.faces);
  record_->useReplacements(&game_.textureReplacements);
  SDL_GPUCommandBuffer *cmd = device_.acquire();
  presentsRecord_ = true;
  record_->countPixels(build.countPixels);
  const RecordView &view = build.view;
  const gpu::RecordRect &display = view.display;
  const bool drewComposed = record_->show(cmd,
                                          *build.record,
                                          build.composed,
                                          build.advances,
                                          buildVram_,
                                          build.scale,
                                          view,
                                          gpu::RecordDepth{.test = build.depth ? &buildDepth_ : nullptr,
                                                           .perspective = build.perspective,
                                                           .shadows = &buildShadows_,
                                                           .covers = &buildCovers_,
                                                           .smooth = build.smooth});
  builtWork_ = record_->work();
  built_ = true;
  // The display, or its wide canvas's view, at the 4:3 display's aspect per column.
  const RecordPicture presented = record_->presented();
  sourceOrigin_ = presented.origin;
  const gpu::RecordRect shown = presented.rect;
  inputs.sx = shown.x0;
  inputs.sy = shown.y0;
  inputs.disp_w = shown.x1 - shown.x0;
  inputs.disp_h = shown.y1 - shown.y0;
  inputs.drawn_x = presented.drawn.x0 - shown.x0;
  inputs.drawn_w = presented.drawn.x1 - presented.drawn.x0;
  inputs.content_w = 0;
  inputs.present_ires = presented.scale > 1 ? presented.scale : 0;
  if (presented.interior != nullptr && presented.origin) {
    inputs.inner_x = presented.interiorRect.x0 - shown.x0;
    inputs.inner_w = presented.interiorRect.x1 - presented.interiorRect.x0;
    inputs.inner_dx = presented.origin->x;
    inputs.inner_dy = presented.origin->y;
  }
  // A crop canvas has its own scale, never the image's.
  if (view.crop.active() && presented.scale != build.scale) {
    // The band of the 4:3 display: its full width over its share of the rows, the scanout window being the band.
    inputs.picture_w = 4 * (display.y1 - display.y0);
    inputs.picture_h = 3 * inputs.disp_h;
    inputs.window_h = 0;
    inputs.window_top = 0;
    inputs.screen_h = 0;
  }
  lucent::debug("recordcheck",
                "composed seq={} over current seq={} final={} drawn={}",
                build.composed != nullptr ? build.composed->sequence() : 0,
                build.record->sequence(),
                build.advances ? 1 : 0,
                drewComposed ? 1 : 0);
  device_.submit(cmd, drewComposed ? "record composed" : "record");
}

bool RenderState::recordShot(const char *path) {
  settle();
  const RecordPicture picture = record_ ? record_->presented() : RecordPicture{};
  if (picture.texture == nullptr) {
    lucent::error("shot", "no record picture has been presented, nothing written to {}", path);
    return false;
  }
  const MappedTransfer image = record_->download(picture);
  if (!image) {
    return false;
  }
  const int scale = picture.scale;
  const int width = (picture.rect.x1 - picture.rect.x0) * scale;
  const int height = (picture.rect.y1 - picture.rect.y0) * scale;
  const int drawnFirst = (picture.drawn.x0 - picture.rect.x0) * scale;
  const int drawnEnd = (picture.drawn.x1 - picture.rect.x0) * scale;
  const std::size_t pixels = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
  const auto *words = reinterpret_cast<const std::uint16_t *>(image.bytes());
  // Columns the record did not draw stay black, as the present shows them.
  std::vector<std::uint8_t> rgb(pixels * 3);
  for (std::size_t i = 0; i < pixels; i++) {
    const int column = static_cast<int>(i % static_cast<std::size_t>(width));
    if (recordBlanked_ || column < drawnFirst || column >= drawnEnd) {
      continue;
    }
    const gpu::VramPixel pixel = gpu::decodeVramPixel(words[i]);
    const present::Rgb8 colour = present::fadeRgb(
        recordFade_, {gpu::scale5to8(pixel.red), gpu::scale5to8(pixel.green), gpu::scale5to8(pixel.blue)});
    rgb[i * 3] = static_cast<std::uint8_t>(colour.red);
    rgb[i * 3 + 1] = static_cast<std::uint8_t>(colour.green);
    rgb[i * 3 + 2] = static_cast<std::uint8_t>(colour.blue);
  }
  if (!debug::writeImageRgb24(path, rgb.data(), width, height)) {
    lucent::error("shot", "record picture not written to {}", path);
    return false;
  }
  lucent::info("shot",
               "record picture -> {} ({}x{} at {}x, from {},{})",
               path,
               width,
               height,
               scale,
               picture.rect.x0,
               picture.rect.y0);
  return true;
}

} // namespace psx::render
