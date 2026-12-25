#include "touch_icon.h"

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <embedded_icons.h>
#include <lucent/log.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>

namespace psx::present {
namespace {

// Picture pixels a unit: a distance is right to half of one.
constexpr int kPixels = 8;
// The pictures are light shapes with dark rims, which a light cap does without.
constexpr int kLight = 128;

struct FreeSurface {
  void operator()(SDL_Surface *surface) const {
    SDL_DestroySurface(surface);
  }
};
using Surface = std::unique_ptr<SDL_Surface, FreeSurface>;

} // namespace

std::optional<TouchIcon> TouchIcon::load(const std::string &name, double side) {
  TouchIcon icon;
  icon.side_ = std::max(1, static_cast<int>(std::lround(side * kPixels)));
  const touch_ui::embedded_icons::Icon *source = touch_ui::embedded_icons::find(name);
  SDL_IOStream *stream = source != nullptr ? SDL_IOFromConstMem(source->bytes, source->size) : nullptr;
  Surface picture;
  if (stream != nullptr) {
    const Surface drawn(IMG_LoadSizedSVG_IO(stream, icon.side_, icon.side_));
    SDL_CloseIO(stream);
    picture.reset(drawn ? SDL_ConvertSurface(drawn.get(), SDL_PIXELFORMAT_RGBA32) : nullptr);
  }
  if (!picture || picture->w < icon.side_ || picture->h < icon.side_) {
    lucent::error("outline", "no picture for the touch button icon {}", name);
    return std::nullopt;
  }
  icon.ink_.reserve(static_cast<std::size_t>(icon.side_) * static_cast<std::size_t>(icon.side_));
  for (int y = 0; y < icon.side_; ++y) {
    const auto *row =
        static_cast<const std::uint8_t *>(picture->pixels) + (static_cast<std::ptrdiff_t>(y) * picture->pitch);
    for (int x = 0; x < icon.side_; ++x) {
      const std::uint8_t *pixel = row + (static_cast<std::ptrdiff_t>(x) * 4);
      icon.ink_.push_back(pixel[0] >= kLight && pixel[3] >= kLight ? 1 : 0);
    }
  }
  return icon;
}

double TouchIcon::inside(double x, double y, double reach) const {
  const int atX = static_cast<int>(std::floor((x * kPixels) + (side_ / 2.0)));
  const int atY = static_cast<int>(std::floor((y * kPixels) + (side_ / 2.0)));
  const bool within = inked(atX, atY);
  const int span = static_cast<int>(std::ceil(reach * kPixels));
  int nearest = span * span;
  for (int dy = -span; dy <= span; ++dy) {
    for (int dx = -span; dx <= span; ++dx) {
      const int away = (dx * dx) + (dy * dy);
      if (away < nearest && inked(atX + dx, atY + dy) != within) {
        nearest = away;
      }
    }
  }
  const double distance = (std::sqrt(nearest) - 0.5) / kPixels;
  return within ? distance : -distance;
}

} // namespace psx::present
