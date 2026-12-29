// art_scene.h — a title's still art as its own screen draws it: VRAM uploads, raw sprites and the triangles of its
// models, drawn on the CPU as the console would, at any height.
#pragma once

#include "vram_rect.h"

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace psx::present {

// Straight-alpha RGBA8, `width * height * 4` bytes.
struct ArtImage {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> rgba;
  // A pixel's width over its height as the picture is meant to be seen: a 512-pixel picture filling a 4:3 screen of
  // 240 lines has 0.625.
  double pixelAspect = 1.0;
  // Drawn at the height the scene named, to be scaled smoothly from there.
  bool scaled = false;
};

// Halfwords for one VRAM rectangle, row after row.
struct ArtUpload {
  gpu::VramRect rect;
  std::vector<std::uint16_t> words;
};

// A raw-texture sprite (GP0 0x65) at a canvas position, through a texpage and CLUT word.
struct ArtSprite {
  int x = 0;
  int y = 0;
  int u = 0;
  int v = 0;
  int width = 0;
  int height = 0;
  std::uint16_t texPage = 0;
  std::uint16_t clut = 0;
};

// A triangle's corner: its place on the canvas, its depth (any unit; the texture is drawn in perspective by it), its
// colour (0x80 leaves a texel as it is) and its texel.
struct ArtCorner {
  float x = 0;
  float y = 0;
  float depth = 1;
  std::array<std::uint8_t, 3> colour{};
  std::uint8_t u = 0;
  std::uint8_t v = 0;
};

// A shaded triangle (GP0 0x30, 0x34), with a texpage and CLUT word when it is textured.
struct ArtTriangle {
  std::array<ArtCorner, 3> corners;
  std::uint16_t texPage = 0;
  std::uint16_t clut = 0;
  bool textured = false;
  // Mixed with what lies behind it by the texpage's blend mode; of a texture only the texels with their mask bit.
  bool blended = false;
};

struct ArtScene {
  // Where the picture is drawn; it overlaps no upload.
  gpu::VramRect canvas;
  std::vector<ArtUpload> uploads;
  // Drawn in order; texel 0 draws nothing.
  std::vector<ArtSprite> sprites;
  // Drawn in order, over the sprites.
  std::vector<ArtTriangle> triangles;
  // The height the picture is drawn at, in square pixels; 0 draws the canvas's own pixels.
  int lines = 0;
  double pixelAspect = 1.0; // ArtImage's
  bool black = false;       // where nothing is drawn; transparent otherwise
};

// The scene drawn over a cleared canvas; a pixel nothing wrote is transparent, or black in a `black` one. nullopt,
// logged, for a canvas outside VRAM or over an upload, or a scene that writes no pixel.
std::optional<ArtImage> drawArt(const ArtScene &scene);

} // namespace psx::present
