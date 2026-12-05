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
  if (restored_) {
    return restored_->canvases;
  }
  return record_ ? record_->canvasWindows() : std::vector<CanvasWindows>{};
}

void RenderState::latchRestoredDisplay() {
  latchDisplay(present::DisplayPresenter::presentedRect(game_.core));
}

void RenderState::restoreRecords(std::vector<CanvasWindows> canvases,
                                 std::vector<present::FrameRecord> records,
                                 std::vector<std::uint16_t> vram) {
  if (record_) {
    // A picture still drawn from a canvas is kept as an image before the canvas is replaced.
    buildDirectImage();
    record_->restore(std::move(canvases), std::move(records), std::move(vram));
    return;
  }
  restored_ = RestoredPicture{std::move(canvases), std::move(records), std::move(vram)};
}

void RenderState::catchUp(const present::FrameRecord &record) {
  if (!record_ || !device_.enabled() || !record_->behind(record)) {
    return;
  }
  lucent::debug("recordcheck", "record {} reached the image without a present", record.sequence());
  SDL_GPUCommandBuffer *cmd = device_.acquire();
  record_->catchUp(cmd, record);
  device_.submit(cmd, "record catch-up");
}

void RenderState::resolve(gpu::VramRect rect, const present::FrameRecord *inProgress, std::span<std::uint16_t> out) {
  const present::FrameRecord &sealed = game_.presentation.currentRecord();
  catchUp(sealed);
  if (!record_ || !record_->holds(sealed)) {
    lucent::error("vram",
                  "{}x{} at {},{} read drawn pixels before the record image holds record {}",
                  rect.width,
                  rect.height,
                  rect.x,
                  rect.y,
                  sealed.sequence());
    std::abort();
  }
  if (inProgress != nullptr && !inProgress->complete()) {
    lucent::error("vram",
                  "{}x{} at {},{} read pixels the record a state load interrupted drew",
                  rect.width,
                  rect.height,
                  rect.x,
                  rect.y);
    std::abort();
  }
  SDL_GPUCommandBuffer *cmd = device_.acquire();
  record_->readNative(cmd, rect, inProgress, out);
}

void RenderState::presentRecord(present::PresentInputs &inputs) {
  presentsRecord_ = false;
  Core &core = game_.core;
  if (!recordPresents()) {
    return;
  }
  const int scale = videoStatus(core).ires;
  if (!record_) {
    record_ = std::make_unique<RecordRasterizer>(device_);
  }
  if (restored_) {
    record_->restore(std::move(restored_->canvases), std::move(restored_->records), std::move(restored_->vram));
    restored_.reset();
  }
  const gpu::RecordRect display = gpu::clampedVramRect({inputs.sx, inputs.sy, inputs.native_w, inputs.disp_h});
  const present::GuestProjectionPlan &plan = core.game->guestDisplay.plan();
  // Either side may take the whole widening, so a canvas reaches twice the symmetric margin.
  const RecordView view{display, plan.widescreen() ? 2 * plan.presentationHorizontalMargin : 0, plan.crop};
  const present::FrameRecord &record = game_.presentation.currentRecord();
  const present::FrameRecord *composed = game_.presentation.composedRecord();
  const bool advances = game_.presentation.composedAdvances();
  const bool depth = game_.mods.depth != 0;
  // Vertex places are kept only while presents draw them: above native scale or testing depth.
  core.vertexPlaces.track(depth || scale > 1);
  const present::OutlineAtlas *outline = game_.outlineText.atlas();
  record_->useOutline(outline,
                      outline != nullptr ? present::buttonFaceColours(*outline, game_.hostInput.glyphs())
                                         : std::array<std::uint32_t, 4>{});
  record_->useReplacements(&game_.textureReplacements);
  SDL_GPUCommandBuffer *cmd = device_.acquire();
  presentsRecord_ = true;
  recordFade_[0] = inputs.fade_mode;
  recordFade_[1] = inputs.fade_r;
  recordFade_[2] = inputs.fade_g;
  recordFade_[3] = inputs.fade_b;
  record_->countPixels(game_.perf.counting());
  const bool drewComposed = record_->show(cmd,
                                          record,
                                          composed,
                                          advances,
                                          core.gpuDevice().drawnVram(),
                                          scale,
                                          view,
                                          gpu::RecordDepth{.test = depth ? &core.depthTest : nullptr,
                                                           .perspective = game_.mods.perspective != 0,
                                                           .shadows = &core.shadowScenes});
  game_.perf.presentWork(record_->work());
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
  // A crop canvas has its own scale, never the image's.
  if (view.crop.active() && presented.scale != scale) {
    // The band of the 4:3 display: its full width over its share of the rows, the scanout window being the band.
    inputs.picture_w = 4 * (display.y1 - display.y0);
    inputs.picture_h = 3 * inputs.disp_h;
    inputs.window_h = 0;
    inputs.window_top = 0;
  }
  lucent::debug("recordcheck",
                "composed seq={} over current seq={} final={} drawn={}",
                composed != nullptr ? composed->sequence() : 0,
                record.sequence(),
                advances ? 1 : 0,
                drewComposed ? 1 : 0);
  device_.submit(cmd, drewComposed ? "record composed" : "record");
  // An in-between has no device picture to match; the t = 1 composed frame at 4:3 must match it.
  if ((drewComposed && (!advances || view.reach > 0)) || !lucent::channel_on("recordcheck")) {
    return;
  }
  checkRecord(record, drewComposed, scale);
}

// The record image against the device's VRAM over the display. The host picture is not dithered and the
// device's is, so dithered draws mismatch by design.
void RenderState::checkRecord(const present::FrameRecord &record, bool drewComposed, int scale) {
  const gpu::DisplayArea area = game_.core.gpuDevice().displayArea();
  const gpu::RecordRect rect = gpu::clampedVramRect({area.x, area.y, area.width, area.height});
  const MappedTransfer image =
      record_->download({drewComposed ? record_->woven().texture : record_->image(), rect, rect, scale});
  if (!image) {
    return;
  }
  const auto *ours = reinterpret_cast<const std::uint16_t *>(image.bytes());
  const std::span<const std::uint16_t> vram = game_.core.gpuDevice().drawnVram().all();
  const int width = rect.x1 - rect.x0;
  long mismatched = 0;
  int firstX = -1;
  int firstY = -1;
  std::uint16_t firstImage = 0;
  std::uint16_t firstDevice = 0;
  for (int row = 0; row < rect.y1 - rect.y0; row++) {
    for (int column = 0; column < width; column++) {
      const std::uint16_t mine = ours[static_cast<std::size_t>(row * scale) * static_cast<std::size_t>(width * scale) +
                                      static_cast<std::size_t>(column * scale)];
      const std::uint16_t device =
          vram[static_cast<std::size_t>(rect.y0 + row) * gpu::kVramWidth + static_cast<std::size_t>(rect.x0 + column)];
      if (mine != device && mismatched++ == 0) {
        firstX = rect.x0 + column;
        firstY = rect.y0 + row;
        firstImage = mine;
        firstDevice = device;
      }
    }
  }
  lucent::debug("recordcheck",
                "seq={} composed={} complete={} entries={} replayed={} resynced={} scale={} undrawn={} "
                "display {}x{}@{},{} mismatched={} first=({},{}) record={:#06x} device={:#06x}",
                record.sequence(),
                drewComposed ? 1 : 0,
                record.complete() ? 1 : 0,
                record.entries().size(),
                record_->replayed(),
                record_->resynced(),
                scale,
                record.undrawnRowParity().value_or(-1),
                width,
                rect.y1 - rect.y0,
                rect.x0,
                rect.y0,
                mismatched,
                firstX,
                firstY,
                firstImage,
                firstDevice);
}

bool RenderState::recordShot(const char *path) {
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
    if (column < drawnFirst || column >= drawnEnd) {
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
