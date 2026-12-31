// render_readback.cpp — what this Game presented, read back: the present image for a present shot, and the
// device's VRAM written out as images or raw words.
#include "core.h"
#include "game.h"
#include "gpu_device.h"
#include "image_writer.h"
#include "render.h"
#include "render_device.h"
#include "render_state.h"

#include <lucent/log.h>

#include <SDL3/SDL_gpu.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace psx::render {

void writePresentShot(
    const char *channel, const char *path, const std::uint8_t *rgba, present::PixelSize size, bool bgra) {
  const std::size_t pixels = static_cast<std::size_t>(size.width) * static_cast<std::size_t>(size.height);
  const std::size_t red = bgra ? 2 : 0;
  std::vector<unsigned char> rgb(pixels * 3);
  long nonBlack = 0;
  for (std::size_t i = 0; i < pixels; i++) {
    rgb[i * 3 + 0] = rgba[i * 4 + red];
    rgb[i * 3 + 1] = rgba[i * 4 + 1];
    rgb[i * 3 + 2] = rgba[i * 4 + 2 - red];
    nonBlack += (rgba[i * 4 + 0] | rgba[i * 4 + 1] | rgba[i * 4 + 2]) != 0 ? 1 : 0;
  }
  const double share = pixels > 0 ? 100.0 * static_cast<double>(nonBlack) / static_cast<double>(pixels) : 0.0;
  if (!debug::writeImageRgb24(path, rgb.data(), size.width, size.height)) {
    lucent::error(channel, "nothing captured for {}; the picture was {:.2f}% non-black", path, share);
    return;
  }
  lucent::info(
      channel, "wrote {} ({}x{}) non-black {}/{} ({:.2f}%)", path, size.width, size.height, nonBlack, pixels, share);
}

void RenderState::ensureScreenImage(PixelSize size) {
  if (screenImage_ == nullptr || screenImageSize_ != size) {
    device_.release(screenImage_);
    device_.release(screenReadback_);
    screenImage_ = device_.makeTexture(size, device_.sinkFormat(), SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
    screenReadback_ = device_.makeTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD,
                                                 static_cast<std::uint32_t>(size.width) * size.height * 4);
    screenImageSize_ = size;
  }
}

bool RenderState::capturePresent() {
  settle();
  if (!device_.enabled() || !device_.up() || (presentImage_ == nullptr && !direct_)) {
    return false;
  }
  const PixelSize size = device_.sinkSize();
  if (std::ranges::find(readbackIsClip_, false) != readbackIsClip_.end() && size != captures_.size) {
    return false; // the window was resized: every picture of one capture has one size
  }
  captures_.size = size;
  captures_.bgra = device_.sinkFormat() == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
  ensureScreenImage(size);
  SDL_GPUCommandBuffer *cmd = device_.acquire();
  recordScreen(cmd, screenImage_, size);
  readbacks_.submit(cmd, screenImage_, {0}, size, "present capture");
  readbackIsClip_.push_back(false);
  return true;
}

bool RenderState::beginClipCapture() {
  settle();
  if (!device_.enabled() || !device_.up()) {
    return false;
  }
  captures_.clipDelaysMs = clip_.beginCopy();
  return captureClipPiece();
}

bool RenderState::captureClipPiece() {
  settle();
  if (!clip_.copyPiece(readbacks_)) {
    return false;
  }
  readbackIsClip_.push_back(true);
  return true;
}

Captures RenderState::takeCaptures() {
  std::vector<std::vector<std::uint8_t>> pictures = readbacks_.take();
  for (std::size_t i = 0; i < pictures.size(); ++i) {
    if (readbackIsClip_[i]) {
      captures_.clip.push_back(std::move(pictures[i]));
    } else {
      captures_.presents.push_back(std::move(pictures[i]));
    }
  }
  readbackIsClip_.clear();
  return std::exchange(captures_, {});
}

MappedTransfer RenderState::screenPixels(const char *what) {
  const PixelSize size = device_.sinkSize();
  ensureScreenImage(size);
  SDL_GPUCommandBuffer *cmd = device_.acquire();
  recordScreen(cmd, screenImage_, size);
  device_.submit(cmd, what);
  return device_.download(screenImage_, {0, 0, size.width, size.height}, screenReadback_, what);
}

void RenderState::presentShot(const char *path) {
  settle();
  if (!device_.enabled() || !device_.up() || (presentImage_ == nullptr && !direct_)) {
    lucent::warn("present_shot", "no present image yet, nothing captured for {}", path);
    return;
  }
  const MappedTransfer rgba = screenPixels("present shot");
  if (!rgba) {
    lucent::error("present_shot", "the GPU refused the readback, nothing captured for {}", path);
    return;
  }
  writePresentShot("present_shot",
                   path,
                   rgba.bytes(),
                   screenImageSize_,
                   device_.sinkFormat() == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM);
}

std::string RenderState::film(const std::string &path) {
  settle();
  const long filmed = std::exchange(filmed_, 0);
  film_.reset();
  if (path.empty()) {
    return lucent::format("film: {} pictures", filmed);
  }
  film_.reset(std::fopen(path.c_str(), "wb"));
  if (!film_) {
    return lucent::format("film REFUSED: cannot open {}", path);
  }
  const PixelSize size = device_.sinkSize();
  const bool bgra = device_.sinkFormat() == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
  return lucent::format("film: {}x{} {}", size.width, size.height, bgra ? "bgra" : "rgba");
}

void RenderState::filmScreen() {
  if (!film_) {
    return;
  }
  const MappedTransfer picture = screenPixels("film");
  const std::size_t bytes =
      static_cast<std::size_t>(screenImageSize_.width) * static_cast<std::size_t>(screenImageSize_.height) * 4;
  if (!picture || std::fwrite(picture.bytes(), 1, bytes, film_.get()) != bytes) {
    lucent::error("film", "the film ends after {} pictures: one could not be written", filmed_);
    film_.reset();
    return;
  }
  ++filmed_;
}

std::optional<present::ArtImage> RenderState::presentPicture(int maxHeight) {
  settle();
  if (!device_.up() || presentImage_ == nullptr) {
    return std::nullopt;
  }
  const PixelSize from = presentImageSize_;
  const int height = std::min(from.height, maxHeight);
  const PixelSize size{from.width * height / from.height, height};
  SDL_GPUTexture *small = device_.makeTexture(size, kPresentImageFormat, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
  present::ArtImage picture{.width = size.width, .height = size.height, .rgba = {}};
  const std::size_t bytes = static_cast<std::size_t>(size.width) * static_cast<std::size_t>(size.height) * 4;
  SDL_GPUTransferBuffer *readback =
      device_.makeTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, static_cast<std::uint32_t>(bytes));
  SDL_GPUBlitInfo blit = {};
  blit.source.texture = presentImage_;
  blit.source.w = static_cast<Uint32>(from.width);
  blit.source.h = static_cast<Uint32>(from.height);
  blit.destination.texture = small;
  blit.destination.w = static_cast<Uint32>(size.width);
  blit.destination.h = static_cast<Uint32>(size.height);
  blit.load_op = SDL_GPU_LOADOP_DONT_CARE;
  blit.filter = SDL_GPU_FILTER_LINEAR;
  SDL_GPUCommandBuffer *cmd = device_.acquire();
  SDL_BlitGPUTexture(cmd, &blit);
  device_.submit(cmd, "present picture");
  if (const MappedTransfer rgba =
          device_.download(small, {0, 0, size.width, size.height}, readback, "present picture")) {
    picture.rgba.assign(rgba.bytes(), rgba.bytes() + bytes);
    for (std::size_t alpha = 3; alpha < bytes; alpha += 4) {
      picture.rgba[alpha] = 0xFF;
    }
  }
  device_.release(small);
  device_.release(readback);
  return picture.rgba.empty() ? std::nullopt : std::optional(std::move(picture));
}

void RenderState::shot(const char *path) {
  settle();
  if (presentsRecord_) {
    recordShot(path);
    return;
  }
  gpu::GpuDevice &guest = game_.core.gpuDevice();
  const gpu::Rgb24Picture picture = guest.picture(lastDisplay_, guest.displayArea().depth24);
  if (!debug::writeImageRgb24(path, picture.pixels.data(), picture.width, picture.height)) {
    lucent::error("gpu_shot", "nothing captured for {}", path);
    return;
  }
  lucent::info("gpu_shot",
               "wrote {} ({}x{} @ {},{})",
               path,
               lastDisplay_.width,
               lastDisplay_.height,
               lastDisplay_.x,
               lastDisplay_.y);
}

void vramRegion(Core &core, const char *path, gpu::VramRect rect) {
  const gpu::Rgb24Picture picture = core.gpuDevice().picture(rect, false);
  if (!debug::writeImageRgb24(path, picture.pixels.data(), picture.width, picture.height)) {
    lucent::error("gpu_vram", "nothing captured for {}", path);
    return;
  }
  lucent::info("gpu_vram", "wrote {} ({}x{} @ {},{})", path, rect.width, rect.height, rect.x, rect.y);
}

void vramWords(Core &core, gpu::VramPoint at, std::span<std::uint16_t> out) {
  const std::span<const std::uint16_t> vram = core.gpuDevice().vram().all();
  const std::size_t row = static_cast<std::size_t>(at.y % gpu::kVramHeight) * gpu::kVramWidth;
  for (std::size_t i = 0; i < out.size(); i++) {
    out[i] = vram[row + ((static_cast<std::size_t>(at.x) + i) & (gpu::kVramWidth - 1))];
  }
}

void vramRaw(Core &core, const char *path) {
  FILE *file = std::fopen(path, "wb");
  if (file == nullptr) {
    lucent::error("gpu_vram", "could not open {}, nothing written", path);
    return;
  }
  const std::span<const std::uint16_t> vram = core.gpuDevice().vram().all();
  std::fwrite(vram.data(), 2, vram.size(), file);
  std::fclose(file);
  lucent::info("gpu_vram", "wrote raw {} ({}x{} u16)", path, gpu::kVramWidth, gpu::kVramHeight);
}

} // namespace psx::render
