// image_writer.h — one host-file boundary for images: RGB24 captures and RGBA8 art.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace psx::debug {

// Writes RGB24 pixels as PPM only for an explicit .ppm suffix; every other suffix uses PNG.
// Returns false when no complete image was written and logs the failing operation at its owner.
bool writeImageRgb24(const char *path, const unsigned char *rgb, int width, int height);

// RGBA8 rows as a PNG; false when no complete image was written.
bool writeImageRgba(const char *path, std::span<const std::uint8_t> rgba, int width, int height);

struct RgbaImage {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> rgba;
};
// Any image SDL_image reads, as RGBA8 rows; none when it cannot be read.
std::optional<RgbaImage> readImageRgba(const char *path);
// Likewise from the file's bytes; none with `error` set.
std::optional<RgbaImage> decodeImageRgba(std::span<const std::uint8_t> bytes, std::string &error);

// Writes `delaysMs.size()` RGBA8 frames of `width`x`height`, packed in order in `rgba`, as one animated PNG
// played once; frame i shows for delaysMs[i]. Returns false when no complete file was written.
bool writeAnimationRgba(const char *path,
                        std::span<const std::uint8_t> rgba,
                        int width,
                        int height,
                        std::span<const std::uint16_t> delaysMs);

} // namespace psx::debug
