#include "outline_text.h"

#include "glyph_set.h"
#include "host_input.h"
#include "pack_hash.h"
#include "prompt_art.h"
#include "record_geometry.h"
#include "touch_icon.h"
#include "ui_assets.h"

#include <lucent/log.h>
#include <msdfgen-ext.h>
#include <msdfgen.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdlib>
#include <deque>
#include <exception>
#include <iterator>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>

namespace psx::present {
namespace {

// Field pixels a texel, whatever the internal scale: a field holds its edges and corners magnified well past this.
constexpr int kFieldScale = 4;
// The distance a field channel spans either side of the edge, field pixels.
constexpr double kFieldRange = 4.0;
// A bevel (OutlineLettering::bevel) looks this far right and down of a pixel, and darkens it where the letter there is
// less than this deep, in field pixels.
constexpr int kBevelStep = 1;
constexpr double kBevelReach = 1.8;
// The buttons a pad family may print in a colour of its own (GlyphSet::faceColour).
constexpr std::uint16_t kFaceButtons =
    psx::input::kButtonTriangle | psx::input::kButtonCircle | psx::input::kButtonCross | psx::input::kButtonSquare;
// Field pixels round each packed tile, repeating its edge, so a filtered sample never reads a neighbour's field.
constexpr int kFieldGutter = 1;
// The packed fields' width, pixels; tiles fill it in shelves.
constexpr int kFieldShelfWidth = 2048;
// The largest field texture a weak GPU takes, pixels a side.
constexpr int kMaxFieldSide = 8192;

// The element of (x, y) in a row-major image `width` wide, `channels` elements a pixel.
constexpr std::size_t offsetOf(int x, int y, int width, int channels = 1) {
  return ((static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) + static_cast<std::size_t>(x)) *
         static_cast<std::size_t>(channels);
}

// A glyph's bitmap: its CLUT indices, the box of its glyph texels (the shadow's excluded), half open, and whether it
// carries the shadow.
struct BitmapGlyph {
  int width = 0;
  int height = 0;
  std::vector<int> indices; // row-major, width x height
  int x0 = 0;
  int y0 = 0;
  int x1 = 0;
  int y1 = 0;
  bool shadowed = false;

  bool empty() const {
    return x1 <= x0;
  }
};

// What a glyph's field is drawn from; a glyph keeps its field while this holds.
struct FieldKey {
  char32_t codepoint = 0;
  OutlineFace face = OutlineFace::Text;
  int x0 = 0;
  int y0 = 0;
  int x1 = 0;
  int y1 = 0;
  bool shadowed = false;
  std::u32string text; // a word glyph's
  std::u32string cap;  // the letters on a keyboard key (GlyphSet::keyLabel) or on a pad button (GlyphSet::padLabel)
  psx::input::PadShape shape = psx::input::PadShape::None; // that pad button's
  std::string icon;                                        // the picture of a touch button (GlyphSet::touchIcon)
  int padHeight = 0;                                       // a button glyph's: how tall its font's buttons are
  double texelWidth = 1;                                   // and how wide a texel is on screen, in its heights
  // A typeset glyph's font line (OutlineFont::typeset): the rows of its capitals' top and of its baseline.
  int capTop = 0;
  int baseline = 0;

  bool keyCap() const {
    return !icon.empty() || (!cap.empty() && shape == psx::input::PadShape::None);
  }

  // A pack's picture of a button (psx::input::PromptArt), drawn from its font; null for any other glyph.
  const psx::input::PackGlyph *picture() const {
    return padHeight != 0 ? psx::input::packGlyphAt(codepoint) : nullptr;
  }

  bool operator==(const FieldKey &) const = default;
};

// A typeset font's line in its cells: the rows most of its capitals and digits top out at and stand on.
struct FontLine {
  int capTop = 0;
  int baseline = 0;

  bool operator==(const FontLine &) const = default;
};

bool shadowTexel(const OutlineFont &font, int index) {
  return index != 0 && std::ranges::find(font.shadowIndices, index) != font.shadowIndices.end();
}

bool glyphTexel(const OutlineFont &font, int index) {
  return index != 0 && !shadowTexel(font, index);
}

// Whether a texel of `bitmap` is its glyph's ink rather than its shadow.
bool glyphInk(const OutlineFont &font, const BitmapGlyph &bitmap, int index) {
  return bitmap.shadowed ? glyphTexel(font, index) : index != 0;
}

const OutlineLettering &letteringOf(const OutlineFont &font, const OutlineGlyph &glyph) {
  return glyph.lettering != nullptr ? *glyph.lettering : font.lettering;
}

BitmapGlyph readGlyph(const OutlineFont &font, std::span<const std::uint16_t> words, const OutlineGlyph &glyph) {
  BitmapGlyph bitmap;
  bitmap.width = glyph.width;
  bitmap.height = glyph.height;
  bitmap.indices.resize(offsetOf(0, bitmap.height, bitmap.width));
  const auto halfWordAt = [words](psx::gpu::VramPoint at) {
    return psx::gpu::vramHalfWord(words, at);
  };
  bool ink = false;
  bool shadow = false;
  for (int y = 0; y < bitmap.height; y++) {
    for (int x = 0; x < bitmap.width; x++) {
      const int index = psx::gpu::fetchIndex(halfWordAt, font.page, glyph.u + x, glyph.v + y);
      bitmap.indices[offsetOf(x, y, bitmap.width)] = index;
      ink = ink || glyphTexel(font, index);
      shadow = shadow || shadowTexel(font, index);
    }
  }
  // A glyph of the shadow's indices alone is drawn in them.
  bitmap.shadowed = ink && shadow;
  bitmap.x0 = bitmap.width;
  bitmap.y0 = bitmap.height;
  for (int y = 0; y < bitmap.height; y++) {
    for (int x = 0; x < bitmap.width; x++) {
      const int index = bitmap.indices[offsetOf(x, y, bitmap.width)];
      if (glyphInk(font, bitmap, index)) {
        bitmap.x0 = std::min(bitmap.x0, x);
        bitmap.y0 = std::min(bitmap.y0, y);
        bitmap.x1 = std::max(bitmap.x1, x + 1);
        bitmap.y1 = std::max(bitmap.y1, y + 1);
      }
    }
  }
  return bitmap;
}

// The CLUT index most of the `inked` texels in rows [y0, y1) hold; 0 without any.
template <class Inked> int mostInked(const BitmapGlyph &bitmap, int y0, int y1, Inked inked) {
  std::array<int, 256> counts{};
  for (int y = y0; y < y1; y++) {
    for (int x = 0; x < bitmap.width; x++) {
      const int index = bitmap.indices[offsetOf(x, y, bitmap.width)];
      if (inked(index)) {
        counts.at(static_cast<std::size_t>(index))++;
      }
    }
  }
  const auto most = std::ranges::max_element(counts);
  return *most != 0 ? static_cast<int>(most - counts.begin()) : 0;
}

// The CLUT index each row of a glyph draws `inked` texels in: the font's gradient runs down the glyph, so a row takes
// the index most of its such texels hold, and a row without any takes the nearest row's.
template <class Inked> std::vector<int> rowIndices(const BitmapGlyph &bitmap, Inked inked) {
  const auto h = static_cast<std::size_t>(bitmap.height);
  std::vector<int> rows(h, 0);
  for (std::size_t y = 0; y < h; y++) {
    rows[y] = mostInked(bitmap, static_cast<int>(y), static_cast<int>(y) + 1, inked);
  }
  std::vector<int> banded(rows);
  for (std::size_t y = 0; y < h; y++) {
    for (std::size_t d = 1; banded[y] == 0 && d < h; d++) {
      if (y >= d && rows[y - d] != 0) {
        banded[y] = rows[y - d];
      } else if (y + d < h && rows[y + d] != 0) {
        banded[y] = rows[y + d];
      }
    }
  }
  return banded;
}

// Whether `glyph` is a capital or a digit of the text face, which set a typeset font's line.
bool setsLine(const OutlineGlyph &glyph) {
  const char32_t c = glyph.codepoint;
  return glyph.face == OutlineFace::Text && glyph.button == 0 && glyph.text.empty() &&
         ((c >= U'A' && c <= U'Z') || (c >= U'0' && c <= U'9'));
}

// The row most of `rows` hold; 0 without any.
int modalRow(std::span<const int> rows) {
  std::map<int, int> counts;
  for (const int row : rows) {
    counts[row]++;
  }
  const auto most = std::ranges::max_element(counts, {}, [](const auto &count) {
    return count.second;
  });
  return most != counts.end() ? most->first : 0;
}

// A typeset font's line from its capitals and digits in `words`.
FontLine lineOf(const OutlineFont &font, std::span<const std::uint16_t> words) {
  std::vector<int> tops;
  std::vector<int> bases;
  for (const OutlineGlyph &glyph : font.glyphs) {
    if (!setsLine(glyph)) {
      continue;
    }
    const BitmapGlyph bitmap = readGlyph(font, words, glyph);
    if (!bitmap.empty()) {
      tops.push_back(bitmap.y0);
      bases.push_back(bitmap.y1);
    }
  }
  return {.capTop = modalRow(tops), .baseline = modalRow(bases)};
}

// How tall the bitmap buttons of `font` are in `words`: the height most of its face buttons have (of all its buttons
// where it has no face button), so one font's buttons share one size whatever each one's own bitmap measures.
int padHeightOf(const OutlineFont &font, std::span<const std::uint16_t> words) {
  std::vector<int> face;
  std::vector<int> other;
  for (const OutlineGlyph &glyph : font.glyphs) {
    if (glyph.button == 0) {
      continue;
    }
    if (const BitmapGlyph bitmap = readGlyph(font, words, glyph); !bitmap.empty()) {
      ((glyph.button & kFaceButtons) != 0 ? face : other).push_back(bitmap.y1 - bitmap.y0);
    }
  }
  return modalRow(face.empty() ? other : face);
}

// The page texels a font's glyphs cover: the box of their rectangles, `originX`/`originY` across VRAM.
OutlineAtlasFont placeOf(const OutlineFont &font) {
  int x0 = std::numeric_limits<int>::max();
  int y0 = std::numeric_limits<int>::max();
  int x1 = 0;
  int y1 = 0;
  for (const OutlineGlyph &glyph : font.glyphs) {
    x0 = std::min<int>(x0, glyph.u);
    y0 = std::min<int>(y0, glyph.v);
    x1 = std::max(x1, glyph.u + glyph.width);
    y1 = std::max(y1, glyph.v + glyph.height);
  }
  if (x1 <= x0 || y1 <= y0) {
    return {};
  }
  return {.originX = (font.page.x << (2 - static_cast<int>(font.page.depth))) + x0,
          .originY = font.page.y + y0,
          .width = x1 - x0,
          .height = y1 - y0};
}

// Flags the glyphs of `font` whose rectangles the texels `primitive` samples overlap; all of them through a texture
// window.
void markDrawn(const OutlineFont &font, const DrawPrimitive &primitive, std::vector<bool> &drawn) {
  const RecordDrawState &state = primitive.state;
  if (state.windowMaskX != 0 || state.windowMaskY != 0) {
    std::fill(drawn.begin(), drawn.end(), true);
    return;
  }
  psx::gpu::RecordRect box = psx::gpu::texelBox(primitive);
  // A polygon's right and bottom coordinates lie on edges the rasterizer leaves undrawn.
  if (primitive.kind != PrimitiveKind::Sprite) {
    box.x1 = std::max(box.x1 - 1, box.x0 + 1);
    box.y1 = std::max(box.y1 - 1, box.y0 + 1);
  }
  // In texels of the font's page from its left edge, as its glyphs' u runs.
  const int depthShift = 2 - static_cast<int>(font.page.depth);
  const int pageU = (state.texPageX << depthShift) - (font.page.x << depthShift);
  const int pageV = state.texPageY - font.page.y;
  const psx::gpu::RecordRect sampled{
      .x0 = pageU + box.x0, .y0 = pageV + box.y0, .x1 = pageU + box.x1, .y1 = pageV + box.y1};
  for (std::size_t i = 0; i < font.glyphs.size(); i++) {
    const OutlineGlyph &glyph = font.glyphs[i];
    const psx::gpu::RecordRect rect{
        .x0 = glyph.u, .y0 = glyph.v, .x1 = glyph.u + glyph.width, .y1 = glyph.v + glyph.height};
    if (psx::gpu::rectsOverlap(sampled, rect)) {
      drawn[i] = true;
    }
  }
}

std::uint8_t fieldByte(float value) {
  return static_cast<std::uint8_t>(std::clamp(value * 256.0f, 0.0f, 255.0f));
}

// What one glyph's field is drawn from, as the worker needs it: the face, the fit and the glyph's tile.
struct FieldJob {
  std::uint64_t layout = 0; // the atlas layout it was asked under
  std::size_t font = 0;
  std::size_t glyph = 0;
  FieldKey key;
  std::string face; // asset file under assets/rml
  double weight = 0;
  double stretch = 0;
  bool typeset = false;
  int shadowX = 0;
  int shadowY = 0;
  int u = 0;
  int v = 0;
  int width = 0;
  int height = 0;
  OutlineLettering lettering; // a word glyph's

  // Whether `other` draws the same field, wherever its glyph lies.
  [[nodiscard]] bool sameField(const FieldJob &other) const {
    return key == other.key && face == other.face && weight == other.weight && stretch == other.stretch &&
           typeset == other.typeset && shadowX == other.shadowX && shadowY == other.shadowY && width == other.width &&
           height == other.height && lettering == other.lettering;
  }
};

// port-assets' cap.svg: a box this many units high with a stroked round rectangle in it, its letters this large.
constexpr double kCapUnits = 72;
constexpr double kCapMargin = 3.5; // from the box to the stroke's outer edge
constexpr double kCapStroke = 5;
constexpr double kCapRadius = 12.5; // the outer edge's corners
constexpr double kCapLetters = 27;  // a capital's height
constexpr double kCapPadding = 12;  // from the box to the letters of a long name
constexpr double kCapPerLetter = 26;
constexpr double kCapPicture = 52;                         // the box of a touch button's picture
constexpr double kCapEnds = 34;                            // a long name's cap is this wide plus kCapPerLetter a letter
constexpr const char *kCapFace = "NotoSans-Bold-keys.ttf"; // also of a pad button's letters

// A pad button's body and letters, in heights of a face button's disc as seen on screen: every button's capitals are as
// tall, a shoulder button is as wide as the cell allows up to kShoulderWidth.
constexpr double kBadgeLetters = 0.5;  // a capital's height
constexpr double kBadgePadding = 0.09; // from the body's side to its letters
constexpr double kShoulderWidth = 1.16;
constexpr double kTriggerWidth = 1.08;
constexpr double kBumperHeight = 0.78;
constexpr double kShoulderCorner = 0.2;
constexpr double kTriggerFoot = 0.42; // a trigger's lower corners

// A button's box in its glyph's cell, texels: centred on the bitmap button's ink, inside the cell.
struct CapBox {
  double left = 0;
  double top = 0;
  double width = 0;
  double height = 0;
};
CapBox buttonBox(const FieldKey &key, double width, double height, double roomX, double roomY) {
  return {.left = std::clamp(((key.x0 + key.x1) - width) / 2.0, 0.0, roomX - width),
          .top = std::clamp(((key.y0 + key.y1) - height) / 2.0, 0.0, roomY - height),
          .width = width,
          .height = height};
}
// A keycap's: as high as its font's bitmap buttons.
CapBox capBoxOf(const FieldKey &key, int cellWidth, int cellHeight) {
  const double height = key.padHeight;
  const double units =
      key.cap.size() > 1 ? kCapEnds + (kCapPerLetter * static_cast<double>(key.cap.size())) : kCapUnits;
  const double width = height * units / kCapUnits / key.texelWidth;
  return buttonBox(key, std::min<double>(width, cellWidth), height, cellWidth, cellHeight);
}

// How far inside a round rectangle centred on the origin (x, y) lies, y up, its lower corners of radius `foot`.
double insideRound(double x, double y, double halfWidth, double halfHeight, double top, double foot) {
  const double radius = y < 0 ? foot : top;
  const double dx = std::abs(x) - (halfWidth - radius);
  const double dy = std::abs(y) - (halfHeight - radius);
  return radius - std::hypot(std::max(dx, 0.0), std::max(dy, 0.0)) - std::min(std::max(dx, dy), 0.0);
}

// Every control point of `shape` through `move`.
template <class Move> void movePoints(msdfgen::Shape &shape, Move move) {
  for (msdfgen::Contour &contour : shape.contours) {
    for (msdfgen::EdgeHolder &edge : contour.edges) {
      msdfgen::EdgeSegment *segment = edge;
      if (auto *linear = dynamic_cast<msdfgen::LinearSegment *>(segment)) {
        for (msdfgen::Point2 &point : linear->p) {
          point = move(point);
        }
      } else if (auto *quadratic = dynamic_cast<msdfgen::QuadraticSegment *>(segment)) {
        for (msdfgen::Point2 &point : quadratic->p) {
          point = move(point);
        }
      } else if (auto *cubic = dynamic_cast<msdfgen::CubicSegment *>(segment)) {
        for (msdfgen::Point2 &point : cubic->p) {
          point = move(point);
        }
      }
    }
  }
}

// msdfgen's edge colours, with each smooth contour white: one colour leaves a channel no edge of the contour sets, and
// where overlapping contours meet, the combiner's per-contour pick then flips that channel between neighbouring texels.
void colourEdges(msdfgen::Shape &shape) {
  msdfgen::edgeColoringSimple(shape, 3.0);
  for (msdfgen::Contour &contour : shape.contours) {
    if (contour.edges.empty()) {
      continue;
    }
    const msdfgen::EdgeColor first = contour.edges.front()->color;
    if (std::ranges::all_of(contour.edges, [first](const msdfgen::EdgeHolder &edge) {
          return edge->color == first;
        })) {
      for (msdfgen::EdgeHolder &edge : contour.edges) {
        edge->color = msdfgen::WHITE;
      }
    }
  }
}

// A drawn field; `rgba` empty where the glyph has no outline.
struct FieldResult {
  FieldJob job;
  std::vector<std::uint8_t> rgba; // the glyph's tile, width x height texels at kFieldScale
};

// The faces and msdfgen's drawing of glyph fields; used by one thread at a time.
// The faces OutlineText::addFace was given, by name; asked from the worker threads.
class AddedFaces {
public:
  static AddedFaces &one() {
    static AddedFaces faces;
    return faces;
  }
  void add(const std::string &name, std::vector<std::uint8_t> font) {
    const std::scoped_lock lock(mutex_);
    faces_.try_emplace(name, std::make_shared<const std::vector<std::uint8_t>>(std::move(font)));
  }
  std::shared_ptr<const std::vector<std::uint8_t>> find(const std::string &name) {
    const std::scoped_lock lock(mutex_);
    const auto at = faces_.find(name);
    return at != faces_.end() ? at->second : nullptr;
  }

private:
  std::mutex mutex_;
  std::map<std::string, std::shared_ptr<const std::vector<std::uint8_t>>> faces_;
};

class FieldGenerator {
public:
  FieldGenerator() : freetype_(msdfgen::initializeFreetype()) {}
  ~FieldGenerator() {
    for (auto &[name, face] : faces_) {
      if (face != nullptr) {
        msdfgen::destroyFont(face);
      }
    }
    if (freetype_ != nullptr) {
      msdfgen::deinitializeFreetype(freetype_);
    }
  }
  FieldGenerator(const FieldGenerator &) = delete;
  FieldGenerator &operator=(const FieldGenerator &) = delete;
  FieldGenerator(FieldGenerator &&) = delete;
  FieldGenerator &operator=(FieldGenerator &&) = delete;

  // The glyph's tile: RGB its outline's field fitted to the bitmap glyph's box, A the shadow's; empty without an
  // outline.
  std::vector<std::uint8_t> draw(const FieldJob &job) {
    const FieldKey &key = job.key;
    if (!key.text.empty()) {
      return letter(job);
    }
    if (key.keyCap()) {
      return keyCap(job);
    }
    if (const psx::input::PackGlyph *picture = key.picture()) {
      return packButton(job, *picture);
    }
    if (!key.cap.empty()) {
      return badge(job);
    }
    const int w = job.width * kFieldScale;
    const int h = job.height * kFieldScale;
    msdfgen::FontHandle *handle = face(job.face, job.weight, job.stretch);
    msdfgen::Shape shape;
    // Glyph 0 is the face's missing-glyph box.
    msdfgen::GlyphIndex glyphIndex;
    double advance = 0;
    if (handle == nullptr || !msdfgen::getGlyphIndex(glyphIndex, handle, msdfgen::unicode_t{key.codepoint}) ||
        glyphIndex.getIndex() == 0 ||
        !msdfgen::loadGlyph(shape, handle, glyphIndex, msdfgen::FONT_SCALING_EM_NORMALIZED, &advance) ||
        shape.contours.empty()) {
      lucent::error("outline",
                    "no outline for the glyph at ({}, {}) (U+{:04X}); it draws its bitmap",
                    job.u,
                    job.v,
                    static_cast<std::uint32_t>(key.codepoint));
      return {};
    }
    std::vector<std::uint8_t> rgba(offsetOf(0, h, w, 4), 0);
    if (key.baseline != 0) {
      handle = narrowed(handle, job, shape, advance);
      shortenDescender(shape, handle, job);
    }
    shape.normalize();
    colourEdges(shape);
    const msdfgen::Shape::Bounds bounds = shape.getBounds();
    // Field pixels measured up from the tile's bottom, as msdfgen's bitmaps run.
    const double left = key.x0 * kFieldScale;
    const double right = key.x1 * kFieldScale;
    const double bottom = h - (key.y1 * kFieldScale);
    const double top = h - (key.y0 * kFieldScale);
    const int shiftX = key.shadowed ? job.shadowX * kFieldScale : 0;
    const Fit fit = key.baseline != 0    ? typesetFit(handle, job, bounds, advance)
                    : key.padHeight != 0 ? buttonFit(job, bounds)
                    : job.typeset ? inkCentredFit(handle, job, bounds, std::max<double>(std::min(w, w - shiftX), right))
                                  : Fit{.scale = msdfgen::Vector2((right - left) / (bounds.r - bounds.l),
                                                                  (top - bottom) / (bounds.t - bounds.b)),
                                        .left = left,
                                        .bottom = bottom};
    const msdfgen::Vector2 scale = fit.scale;
    const double width = (bounds.r - bounds.l) * scale.x;
    const double height = (bounds.t - bounds.b) * scale.y;
    const double outlineLeft = fit.left;
    const msdfgen::Vector2 translate(outlineLeft / scale.x - bounds.l, fit.bottom / scale.y - bounds.b);
    const msdfgen::DistanceMapping mapping(msdfgen::Range(kFieldRange / std::min(scale.x, scale.y)));
    // The shadow is the glyph moved by its offset, field pixels right and up.
    const int shiftY = key.shadowed ? -job.shadowY * kFieldScale : 0;
    // Past the outline's box and its shadow by more than the range, every field pixel is outside: only the box between
    // is generated.
    const int pad = static_cast<int>(std::ceil(kFieldRange)) + 1;
    const int cropX0 = std::max(0, static_cast<int>(std::min(left, outlineLeft)) + std::min(0, shiftX) - pad);
    const int cropX1 = std::min(w, static_cast<int>(std::max(right, outlineLeft + width)) + std::max(0, shiftX) + pad);
    const int cropY0 = std::max(0, static_cast<int>(std::min(bottom, fit.bottom)) + std::min(0, shiftY) - pad);
    const int cropY1 = std::min(h, static_cast<int>(std::max(top, fit.bottom + height)) + std::max(0, shiftY) + pad);
    const msdfgen::Vector2 cropped(translate.x - (cropX0 / scale.x), translate.y - (cropY0 / scale.y));
    const msdfgen::SDFTransformation placed(msdfgen::Projection(scale, cropped), mapping);
    msdfgen::MSDFGeneratorConfig generate;
    generate.errorCorrection.mode = msdfgen::ErrorCorrectionConfig::DISABLED;
    msdfgen::MSDFGeneratorConfig correct;
    correct.errorCorrection.distanceCheckMode = msdfgen::ErrorCorrectionConfig::DO_NOT_CHECK_DISTANCE;
    msdfgen::Bitmap<float, 3> field(cropX1 - cropX0, cropY1 - cropY0);
    msdfgen::generateMSDF(field, shape, placed, generate);
    // Variable faces keep overlapping contours: the fields take their sign from the nonzero fill, then the MSDF its
    // error correction, as msdfgen's scanline pass does.
    msdfgen::distanceSignCorrection(field, shape, placed, msdfgen::FILL_NONZERO);
    msdfgen::msdfErrorCorrection(field, shape, placed, correct);
    const auto inCrop = [&](int x, int y) {
      return x >= cropX0 && x < cropX1 && y >= cropY0 && y < cropY1;
    };
    for (int y = cropY0; y < cropY1; y++) {
      for (int x = cropX0; x < cropX1; x++) {
        std::uint8_t *pixel = &rgba[offsetOf(x, h - 1 - y, w, 4)];
        const float *channels = field(x - cropX0, y - cropY0);
        pixel[0] = fieldByte(channels[0]);
        pixel[1] = fieldByte(channels[1]);
        pixel[2] = fieldByte(channels[2]);
        if (key.shadowed && inCrop(x - shiftX, y - shiftY)) {
          const float *cast = field(x - shiftX - cropX0, y - shiftY - cropY0);
          pixel[3] = fieldByte(msdfgen::median(cast[0], cast[1], cast[2]));
        }
      }
    }
    return rgba;
  }

private:
  // One letter of a word, in field pixels measured up from the tile's bottom.
  struct LetterBox {
    double left = 0;
    double right = 0;
    double bottom = 0;
    double top = 0;
  };

  // The letters of `job.key.cap` laid out along the baseline from 0, in ems; no contours where the face lacks one.
  static msdfgen::Shape capLetters(msdfgen::FontHandle *handle, const FieldJob &job) {
    msdfgen::Shape name;
    double pen = 0;
    for (const char32_t codepoint : job.key.cap) {
      msdfgen::Shape glyph;
      double advance = 0;
      if (!msdfgen::loadGlyph(
              glyph, handle, msdfgen::unicode_t{codepoint}, msdfgen::FONT_SCALING_EM_NORMALIZED, &advance)) {
        lucent::error("outline", "no outline for U+{:04X} in {}", static_cast<std::uint32_t>(codepoint), job.face);
        return {};
      }
      movePoints(glyph, [pen](msdfgen::Point2 point) {
        return msdfgen::Point2(point.x + pen, point.y);
      });
      for (msdfgen::Contour &contour : glyph.contours) {
        name.contours.push_back(std::move(contour));
      }
      pen += advance;
    }
    return name;
  }

  // The distance field of `name`, whose points are field pixels of a w x h tile, over `range` of them.
  static msdfgen::Bitmap<float, 1> letterField(msdfgen::Shape &name, int w, int h, double range) {
    name.normalize();
    const msdfgen::SDFTransformation placed(msdfgen::Projection(msdfgen::Vector2(1.0), msdfgen::Vector2(0.0)),
                                            msdfgen::DistanceMapping(msdfgen::Range(range)));
    msdfgen::Bitmap<float, 1> field(w, h);
    msdfgen::generateSDF(field, name, placed);
    msdfgen::distanceSignCorrection(field, name, placed, msdfgen::FILL_NONZERO);
    return field;
  }

  // The scale that makes `em` (a letter's height, ems) about `texels` high, in whole texels, and the middle nearest to
  // `middle` that puts its lower edge between two texel rows: a letter's bars then fall on pixels at native resolution.
  static double wholeRowsScale(double em, double texels) {
    return std::max(1.0, std::round(texels)) * kFieldScale / em;
  }
  static double onRows(double middle, double tall) {
    return (std::round((middle - (tall / 2)) / kFieldScale) * kFieldScale) + (tall / 2);
  }

  // The size a face button's disc has in its cell, texel rows: its font's buttons' height, or the cell's room where
  // that is smaller.
  static double discSize(const FieldJob &job) {
    return std::min<double>(job.key.padHeight, std::min<double>(roomOf(job) * job.key.texelWidth, job.height));
  }
  static int roomOf(const FieldJob &job) {
    return job.width - (job.key.shadowed ? job.shadowX : 0);
  }

  // A pad button with letters: its body with the letters cut out of it, as PromptFont draws one, but every body of one
  // font lettered at one size and in proportion in the cell.
  std::vector<std::uint8_t> badge(const FieldJob &job) {
    using psx::input::PadShape;
    msdfgen::FontHandle *handle = face(job.face, 0, 0);
    if (handle == nullptr) {
      return {};
    }
    msdfgen::Shape name = capLetters(handle, job);
    if (name.contours.empty()) {
      return {};
    }
    const int w = job.width * kFieldScale;
    const int h = job.height * kFieldScale;
    const PadShape shape = job.key.shape;
    const double disc = discSize(job);
    const double across = disc / job.key.texelWidth; // the same in texel columns
    const double room = roomOf(job);
    const CapBox box = buttonBox(job.key,
                                 shape == PadShape::Disc      ? across
                                 : shape == PadShape::Trigger ? std::min(across * kTriggerWidth, room)
                                                              : std::min(across * kShoulderWidth, room),
                                 shape == PadShape::Bumper ? std::round(disc * kBumperHeight) : disc,
                                 room,
                                 job.height);
    const double unit = disc * kFieldScale;
    const double width = box.width * kFieldScale;
    const double height = box.height * kFieldScale;
    const double midX = (box.left * kFieldScale) + (width / 2);
    const double midY = h - (box.top * kFieldScale) - (height / 2); // up from the tile's bottom
    const msdfgen::Shape::Bounds bounds = name.getBounds();
    const double capitals = capHeight(handle);
    const double scaleY = wholeRowsScale(capitals, kBadgeLetters * disc);
    const double lettersY = onRows(midY, capitals * scaleY);
    const double aspect = job.key.texelWidth;
    const double scaleX =
        std::min(scaleY / aspect, (width - (2 * kBadgePadding * unit / aspect)) / (bounds.r - bounds.l));
    movePoints(name, [&](msdfgen::Point2 point) {
      return msdfgen::Point2(midX + ((point.x - ((bounds.l + bounds.r) / 2)) * scaleX),
                             lettersY + ((point.y - (capitals / 2)) * scaleY));
    });
    const msdfgen::Bitmap<float, 1> letters = letterField(name, w, h, kFieldRange);
    const double corner = shape == PadShape::Disc ? unit / 2 : kShoulderCorner * unit;
    const double foot = shape == PadShape::Trigger ? kTriggerFoot * unit : corner;
    const auto body = [&](int x, int y) {
      const double inside =
          insideRound((x + 0.5 - midX) * aspect, y + 0.5 - midY, width * aspect / 2, height / 2, corner, foot);
      return (inside / kFieldRange) + 0.5;
    };
    const int shiftX = job.key.shadowed ? job.shadowX * kFieldScale : 0;
    const int shiftY = job.key.shadowed ? -job.shadowY * kFieldScale : 0;
    std::vector<std::uint8_t> rgba(offsetOf(0, h, w, 4), 0);
    for (int y = 0; y < h; y++) {
      for (int x = 0; x < w; x++) {
        std::uint8_t *pixel = &rgba[offsetOf(x, h - 1 - y, w, 4)];
        const double face = std::min(body(x, y), 1.0 - static_cast<double>(*letters(x, y)));
        std::fill_n(pixel, 3, fieldByte(static_cast<float>(face)));
        // The body's alone, so it shows through the letters in one piece; without a shadow it is the letters' backing.
        pixel[3] = fieldByte(static_cast<float>(body(x - shiftX, y - shiftY)));
      }
    }
    return rgba;
  }

  // A pack's picture of a button (OutlineAtlas): its shape, its coloured part, and its silhouette, which is dark behind
  // the marks cut out of it.
  std::vector<std::uint8_t> packButton(const FieldJob &job, const psx::input::PackGlyph &picture) {
    msdfgen::FontHandle *handle = face(job.face, 0, 0);
    const auto load = [&](msdfgen::Shape &shape, char32_t codepoint) {
      return handle != nullptr &&
             msdfgen::loadGlyph(shape, handle, msdfgen::unicode_t{codepoint}, msdfgen::FONT_SCALING_EM_NORMALIZED) &&
             !shape.contours.empty();
    };
    msdfgen::Shape shape;
    msdfgen::Shape accent;
    if (!load(shape, picture.codepoint) || (picture.accented && !load(accent, picture.codepoint + 1))) {
      lucent::error("outline", "no picture {} in {}; the button draws its bitmap", picture.name, job.face);
      return {};
    }
    msdfgen::Shape::Bounds bounds = shape.getBounds();
    if (picture.accented) {
      const msdfgen::Shape::Bounds lit = accent.getBounds();
      bounds = {
          std::min(bounds.l, lit.l), std::min(bounds.b, lit.b), std::max(bounds.r, lit.r), std::max(bounds.t, lit.t)};
    }
    const Fit fit = buttonFit(job, bounds);
    const auto place = [&](msdfgen::Point2 point) {
      return msdfgen::Point2(fit.left + ((point.x - bounds.l) * fit.scale.x),
                             fit.bottom + ((point.y - bounds.b) * fit.scale.y));
    };
    movePoints(shape, place);
    movePoints(accent, place);
    // The marks run against the body's contours.
    msdfgen::Shape body;
    const auto size = [](const msdfgen::Contour &contour) {
      double l = 0;
      double b = 0;
      double r = 0;
      double t = 0;
      l = b = std::numeric_limits<double>::max();
      r = t = std::numeric_limits<double>::lowest();
      contour.bound(l, b, r, t);
      return (r - l) * (t - b);
    };
    const int outward = std::ranges::max(shape.contours, {}, size).winding();
    std::ranges::copy_if(shape.contours, std::back_inserter(body.contours), [outward](const msdfgen::Contour &contour) {
      return contour.winding() == outward;
    });
    const int w = job.width * kFieldScale;
    const int h = job.height * kFieldScale;
    const msdfgen::Bitmap<float, 1> ink = letterField(shape, w, h, kFieldRange);
    const msdfgen::Bitmap<float, 1> silhouette = letterField(body, w, h, kFieldRange);
    std::optional<msdfgen::Bitmap<float, 1>> lit;
    if (picture.accented) {
      lit = letterField(accent, w, h, kFieldRange);
    }
    std::vector<std::uint8_t> rgba(offsetOf(0, h, w, 4), 0);
    for (int y = 0; y < h; y++) {
      for (int x = 0; x < w; x++) {
        std::uint8_t *pixel = &rgba[offsetOf(x, h - 1 - y, w, 4)];
        pixel[0] = fieldByte(*ink(x, y));
        // A little past its edge, so no line of the ground shows where it meets the shape.
        pixel[1] = lit ? fieldByte(*(*lit)(x, y) + 0.03f) : 0;
        pixel[2] = fieldByte(*silhouette(x, y));
        pixel[3] = 255;
      }
    }
    return rgba;
  }

  // A keyboard key's tile (OutlineAtlas): cap.svg in the cell, its letters centred on it. A touch button's is a round
  // cap with its picture.
  std::vector<std::uint8_t> keyCap(const FieldJob &job) {
    const int w = job.width * kFieldScale;
    const int h = job.height * kFieldScale;
    const CapBox box = capBoxOf(job.key, job.width, job.height);
    const double unit = box.height * kFieldScale / kCapUnits;
    const double width = box.width * kFieldScale;
    const double height = box.height * kFieldScale;
    const double midX = (box.left * kFieldScale) + (width / 2);
    const double midY = h - (box.top * kFieldScale) - (height / 2); // up from the tile's bottom
    const double aspect = job.key.texelWidth;
    const bool picture = !job.key.icon.empty();
    const std::optional<msdfgen::Bitmap<float, 1>> field =
        picture ? pictureField(job, midX, midY, kCapPicture * unit) : capLetterField(job, box);
    if (!field) {
      return {};
    }
    const double radius = picture ? (height / 2) - (kCapMargin * unit) : kCapRadius * unit;
    const auto channel = [](double inside) {
      return fieldByte(static_cast<float>((inside / kFieldRange) + 0.5));
    };
    std::vector<std::uint8_t> rgba(offsetOf(0, h, w, 4), 0);
    for (int y = 0; y < h; y++) {
      for (int x = 0; x < w; x++) {
        const double cap = insideRound((x + 0.5 - midX) * aspect,
                                       y + 0.5 - midY,
                                       (width * aspect / 2) - (kCapMargin * unit),
                                       (height / 2) - (kCapMargin * unit),
                                       radius,
                                       radius);
        std::uint8_t *pixel = &rgba[offsetOf(x, h - 1 - y, w, 4)];
        pixel[0] = fieldByte(*(*field)(x, y));
        pixel[1] = channel(cap - (kCapStroke * unit));
        pixel[2] = channel(cap);
        pixel[3] = 255;
      }
    }
    return rgba;
  }

  // The field of a touch button's picture, `side` field pixels high around (midX, midY); none without the picture.
  static std::optional<msdfgen::Bitmap<float, 1>>
  pictureField(const FieldJob &job, double midX, double midY, double side) {
    const std::optional<TouchIcon> icon = TouchIcon::load(job.key.icon, side);
    if (!icon) {
      return std::nullopt;
    }
    msdfgen::Bitmap<float, 1> field(job.width * kFieldScale, job.height * kFieldScale);
    for (int y = 0; y < field.height(); y++) {
      for (int x = 0; x < field.width(); x++) {
        const double inside = icon->inside((x + 0.5 - midX) * job.key.texelWidth, midY - (y + 0.5), kFieldRange / 2);
        *field(x, y) = static_cast<float>((inside / kFieldRange) + 0.5);
      }
    }
    return field;
  }

  // The field of a key's letters centred on its cap `box`; none without its face or a letter's outline.
  std::optional<msdfgen::Bitmap<float, 1>> capLetterField(const FieldJob &job, const CapBox &box) {
    msdfgen::FontHandle *handle = face(job.face, 0, 0);
    if (handle == nullptr) {
      return std::nullopt;
    }
    msdfgen::Shape name = capLetters(handle, job);
    if (name.contours.empty()) {
      return std::nullopt;
    }
    const int w = job.width * kFieldScale;
    const int h = job.height * kFieldScale;
    const double unit = box.height * kFieldScale / kCapUnits;
    const double width = box.width * kFieldScale;
    const double midX = (box.left * kFieldScale) + (width / 2);
    const double midY = h - ((box.top + (box.height / 2)) * kFieldScale);
    const msdfgen::Shape::Bounds bounds = name.getBounds();
    const double scaleY = wholeRowsScale(capHeight(handle), kCapLetters * box.height / kCapUnits);
    const double aspect = job.key.texelWidth;
    const double scaleX =
        std::min(scaleY / aspect, (width - (2 * kCapPadding * unit / aspect)) / (bounds.r - bounds.l));
    // Capitals stand centred; an arrow is centred on itself.
    const bool single = job.key.cap.size() == 1;
    const double middle = single ? (bounds.b + bounds.t) / 2 : capHeight(handle) / 2;
    const double lettersY = onRows(midY, (single ? bounds.t - bounds.b : capHeight(handle)) * scaleY);
    movePoints(name, [&](msdfgen::Point2 point) {
      return msdfgen::Point2(midX + ((point.x - ((bounds.l + bounds.r) / 2)) * scaleX),
                             lettersY + ((point.y - middle) * scaleY));
    });
    return letterField(name, w, h, kFieldRange);
  }

  // A word glyph's tile (OutlineAtlas): its letters fill the rectangle inside the rim and the shadow.
  std::vector<std::uint8_t> letter(const FieldJob &job) {
    const OutlineLettering &style = job.lettering;
    msdfgen::FontHandle *handle = face(job.face, job.weight, job.stretch);
    if (handle == nullptr) {
      return {};
    }
    msdfgen::Shape word;
    std::vector<LetterBox> letters;
    double pen = 0;
    for (const char32_t codepoint : job.key.text) {
      msdfgen::Shape glyph;
      double advance = 0;
      if (!msdfgen::loadGlyph(
              glyph, handle, msdfgen::unicode_t{codepoint}, msdfgen::FONT_SCALING_EM_NORMALIZED, &advance)) {
        lucent::error("outline", "no outline for U+{:04X} in {}", static_cast<std::uint32_t>(codepoint), job.face);
        return {};
      }
      movePoints(glyph, [&](msdfgen::Point2 point) {
        return msdfgen::Point2(point.x + pen + (style.lean * point.y), point.y);
      });
      if (!glyph.contours.empty()) {
        const msdfgen::Shape::Bounds bounds = glyph.getBounds();
        letters.push_back({.left = bounds.l, .right = bounds.r, .bottom = bounds.b, .top = bounds.t});
        for (msdfgen::Contour &contour : glyph.contours) {
          word.contours.push_back(std::move(contour));
        }
      }
      pen += advance;
    }
    if (word.contours.empty()) {
      return {};
    }
    // Into field pixels: the letters fill the rectangle less the rim round them and the shadow right of and below them.
    const int w = job.width * kFieldScale;
    const int h = job.height * kFieldScale;
    const double rim = style.rimWidth * kFieldScale;
    const double left = rim;
    const double right = w - rim - (job.shadowX * kFieldScale);
    const double bottom = rim + (job.shadowY * kFieldScale);
    const double top = h - rim;
    const msdfgen::Shape::Bounds bounds = word.getBounds();
    const double scaleX = (right - left) / (bounds.r - bounds.l);
    const double scaleY = (top - bottom) / (bounds.t - bounds.b);
    const auto fit = [&](msdfgen::Point2 point) {
      return msdfgen::Point2(left + ((point.x - bounds.l) * scaleX), bottom + ((point.y - bounds.b) * scaleY));
    };
    movePoints(word, fit);
    for (LetterBox &box : letters) {
      const msdfgen::Point2 low = fit(msdfgen::Point2(box.left, box.bottom));
      const msdfgen::Point2 high = fit(msdfgen::Point2(box.right, box.top));
      box = {.left = low.x, .right = high.x, .bottom = low.y, .top = high.y};
    }
    word.normalize();
    // True distances in field pixels, this far either side of the edge.
    constexpr double kReach = 32.0;
    const msdfgen::SDFTransformation placed(msdfgen::Projection(msdfgen::Vector2(1.0), msdfgen::Vector2(0.0)),
                                            msdfgen::DistanceMapping(msdfgen::Range(kReach)));
    msdfgen::Bitmap<float, 1> field(w, h);
    msdfgen::generateSDF(field, word, placed);
    msdfgen::distanceSignCorrection(field, word, placed, msdfgen::FILL_NONZERO);
    const auto distance = [&](int x, int y) {
      return (*field(std::clamp(x, 0, w - 1), std::clamp(y, 0, h - 1)) - 0.5) * kReach;
    };
    const int shadowX = job.shadowX * kFieldScale;
    const int shadowY = job.shadowY * kFieldScale;
    std::vector<std::uint8_t> rgba(offsetOf(0, h, w, 4), 0);
    for (int y = 0; y < h; y++) {
      for (int x = 0; x < w; x++) {
        const double inside = distance(x, y);
        // The shadow lies right and below: up the bitmap is down the tile.
        const double rimmed = std::max(inside, distance(x - shadowX, y + shadowY)) + rim;
        std::uint8_t *pixel = &rgba[offsetOf(x, h - 1 - y, w, 4)];
        pixel[0] = fieldByte(static_cast<float>((inside / kFieldRange) + 0.5));
        pixel[1] = fieldByte(static_cast<float>((rimmed / kFieldRange) + 0.5));
        const double down = std::pow(shade(letters, x + 0.5, y + 0.5), style.gloss);
        // The light comes from the upper left: a stroke darkens where its edge is near to the right and below.
        const double edge = 1.0 - std::clamp(distance(x + kBevelStep, y - kBevelStep) / kBevelReach, 0.0, 1.0);
        pixel[2] = fieldByte(static_cast<float>(std::min((style.fall * down) + (style.bevel * edge), 1.0)));
        pixel[3] = 255;
      }
    }
    return rgba;
  }

  // How far down its letter (the one whose span holds `x`, nearest its middle) the pixel at (x, y) lies, 0 to 1.
  static double shade(std::span<const LetterBox> letters, double x, double y) {
    const LetterBox *nearest = &letters.front();
    double best = std::numeric_limits<double>::max();
    for (const LetterBox &box : letters) {
      const double away = std::abs(x - ((box.left + box.right) / 2)) - ((box.right - box.left) / 2);
      if (away < best) {
        best = away;
        nearest = &box;
      }
    }
    return std::clamp((nearest->top - y) / (nearest->top - nearest->bottom), 0.0, 1.0);
  }

  // An outline's place in its tile: its scale, and the field pixels its bounds' left and bottom land on.
  struct Fit {
    msdfgen::Vector2 scale;
    double left = 0;
    double bottom = 0;
  };

  // A typeset font's scale, field pixels an em: its capitals as tall as the font's.
  double typesetSize(msdfgen::FontHandle *handle, const FieldJob &job) {
    return (job.key.baseline - job.key.capTop) * kFieldScale / capHeight(handle);
  }

  // A typeset glyph too wide for its cell from the face at the width (wdth) that fits it, down to the axis's least:
  // `shape` and `advance` reloaded from that instance, which the result is.
  msdfgen::FontHandle *
  narrowed(msdfgen::FontHandle *handle, const FieldJob &job, msdfgen::Shape &shape, double &advance) {
    const double room = (job.width - job.shadowX) * kFieldScale / typesetSize(handle, job);
    const auto inkWidth = [](const msdfgen::Shape &outline) {
      const msdfgen::Shape::Bounds bounds = outline.getBounds();
      return bounds.r - bounds.l;
    };
    const double wide = inkWidth(shape);
    std::vector<msdfgen::FontVariationAxis> axes;
    if (wide <= room || !msdfgen::listFontVariationAxes(axes, freetype_, handle)) {
      return handle;
    }
    const auto axis = std::ranges::find_if(axes, [](const msdfgen::FontVariationAxis &each) {
      return std::string_view(each.tag.characters, 4) == "wdth";
    });
    if (axis == axes.end()) {
      return handle;
    }
    const double stretch = job.stretch != 0 ? job.stretch : axis->defaultValue;
    const auto load = [&](double at) {
      msdfgen::FontHandle *instance = face(job.face, job.weight, at);
      msdfgen::Shape outline;
      double step = 0;
      if (instance == nullptr ||
          !msdfgen::loadGlyph(
              outline, instance, msdfgen::unicode_t{job.key.codepoint}, msdfgen::FONT_SCALING_EM_NORMALIZED, &step) ||
          outline.contours.empty()) {
        return false;
      }
      shape = std::move(outline);
      advance = step;
      handle = instance;
      return true;
    };
    if (!load(axis->minValue)) {
      return handle;
    }
    const double narrowest = inkWidth(shape);
    if (narrowest < room) {
      // Ink width runs near linearly along the axis.
      load(std::floor(stretch - ((stretch - axis->minValue) * (wide - room) / (wide - narrowest))));
    }
    return handle;
  }

  // A typeset glyph's part below the baseline squashed to end at the cell's bottom, as pixel fonts shorten descenders.
  void shortenDescender(msdfgen::Shape &shape, msdfgen::FontHandle *handle, const FieldJob &job) {
    const double below = (job.height - job.key.baseline) * kFieldScale / typesetSize(handle, job);
    const double depth = -shape.getBounds().b;
    if (depth <= below) {
      return;
    }
    movePoints(shape, [squash = below / depth](msdfgen::Point2 point) {
      return point.y < 0 ? msdfgen::Point2(point.x, point.y * squash) : point;
    });
  }

  // A typeset glyph (OutlineFont::typeset): the face's own proportions, its capitals as tall as the font's, on the
  // font's baseline with its advance centred in the cell left of the shadow; a glyph too wide for that is squeezed to
  // it.
  Fit typesetFit(msdfgen::FontHandle *handle,
                 const FieldJob &job,
                 const msdfgen::Shape::Bounds &bounds,
                 double advance) {
    const double baseline = (job.height - job.key.baseline) * kFieldScale;
    const double size = typesetSize(handle, job);
    const double room = (job.width - job.shadowX) * kFieldScale;
    const double scaleX = std::min(size, room / (bounds.r - bounds.l));
    const double ink = (bounds.r - bounds.l) * scaleX;
    const double pen = (room - (advance * scaleX)) / 2;
    return {.scale = msdfgen::Vector2(scaleX, size),
            .left = std::clamp(pen + (bounds.l * scaleX), 0.0, room - ink),
            .bottom = baseline + (bounds.b * size)};
  }

  // A symbol of a typeset font: its proportions at its bitmap glyph's height, centred on that ink, squeezed to the
  // ink's width where that is narrower but never below the face's scale at the cell's line height, no wider than
  // `room` field pixels.
  static Fit
  inkCentredFit(msdfgen::FontHandle *handle, const FieldJob &job, const msdfgen::Shape::Bounds &bounds, double room) {
    const FieldKey &key = job.key;
    const double left = key.x0 * kFieldScale;
    const double right = key.x1 * kFieldScale;
    const double fillX = (right - left) / (bounds.r - bounds.l);
    const double fillY = (key.y1 - key.y0) * kFieldScale / (bounds.t - bounds.b);
    msdfgen::FontMetrics metrics{};
    const bool measured = msdfgen::getFontMetrics(metrics, handle, msdfgen::FONT_SCALING_EM_NORMALIZED) &&
                          metrics.ascenderY > metrics.descenderY;
    const double line = measured ? job.height * kFieldScale / (metrics.ascenderY - metrics.descenderY) : fillX;
    const double scaleX = std::min({fillY, std::max(fillX, line), room / (bounds.r - bounds.l)});
    const double width = (bounds.r - bounds.l) * scaleX;
    return {.scale = msdfgen::Vector2(scaleX, fillY),
            .left = std::clamp(((left + right) - width) / 2, 0.0, room - width),
            .bottom = static_cast<double>((job.height - key.y1) * kFieldScale)};
  }

  // A pad button without letters: PromptFont's own proportions, as large as fits a face button's height and a shoulder
  // button's width, centred on the bitmap button's ink.
  static Fit buttonFit(const FieldJob &job, const msdfgen::Shape::Bounds &bounds) {
    const double disc = discSize(job);
    const double room = roomOf(job);
    const double aspect = job.key.texelWidth;
    const double scale =
        std::min(disc / (bounds.t - bounds.b), std::min(disc * kShoulderWidth, room * aspect) / (bounds.r - bounds.l));
    const CapBox box =
        buttonBox(job.key, (bounds.r - bounds.l) * scale / aspect, (bounds.t - bounds.b) * scale, room, job.height);
    return {.scale = msdfgen::Vector2(scale * kFieldScale / aspect, scale * kFieldScale),
            .left = box.left * kFieldScale,
            .bottom = (job.height - box.top - box.height) * kFieldScale};
  }

  // The face's 'H' height, in ems.
  double capHeight(msdfgen::FontHandle *handle) {
    const auto [at, added] = capHeights_.try_emplace(handle, 0.0);
    if (!added) {
      return at->second;
    }
    msdfgen::Shape shape;
    if (!msdfgen::loadGlyph(shape, handle, msdfgen::unicode_t{U'H'}, msdfgen::FONT_SCALING_EM_NORMALIZED) ||
        shape.contours.empty() || shape.getBounds().t <= 0) {
      lucent::error("outline", "a typeset face has no 'H' to measure its capitals by");
      std::abort();
    }
    at->second = shape.getBounds().t;
    return at->second;
  }

  msdfgen::FontHandle *face(const std::string &name, double weight, double stretch) {
    const auto [at, added] = faces_.try_emplace({name, weight, stretch}, nullptr);
    if (!added) {
      return at->second;
    }
    std::string path = name;
    if (const std::shared_ptr<const std::vector<std::uint8_t>> bytes = AddedFaces::one().find(name)) {
      addedFaces_.push_back(bytes);
      at->second = freetype_ != nullptr
                       ? msdfgen::loadFontData(freetype_, bytes->data(), static_cast<int>(bytes->size()))
                       : nullptr;
      // The weight and width a title asks of its own face are not this one's.
      weight = 0;
      stretch = 0;
    } else {
      psx::ui::AssetSet assets;
      if (freetype_ == nullptr || !assets.open() || !assets.require(name.c_str(), path)) {
        return nullptr;
      }
      at->second = msdfgen::loadFont(freetype_, path.c_str());
    }
    if (at->second == nullptr) {
      lucent::error("outline", "font {} present but FreeType rejected it", path);
      return nullptr;
    }
    if (weight != 0 &&
        !msdfgen::setFontVariationAxis(freetype_, at->second, msdfgen::FontVariationAxis::Tag("wght"), weight)) {
      lucent::error("outline", "font {} has no weight axis to set to {}", path, weight);
    }
    if (stretch != 0 &&
        !msdfgen::setFontVariationAxis(freetype_, at->second, msdfgen::FontVariationAxis::Tag("wdth"), stretch)) {
      lucent::error("outline", "font {} has no width axis to set to {}", path, stretch);
    }
    return at->second;
  }

  msdfgen::FreetypeHandle *freetype_ = nullptr;
  std::map<std::tuple<std::string, double, double>, msdfgen::FontHandle *> faces_; // by file, weight and stretch
  std::map<msdfgen::FontHandle *, double> capHeights_;
  std::vector<std::shared_ptr<const std::vector<std::uint8_t>>> addedFaces_; // read by their handles
};

// Draws asked fields on its own thread, oldest first; the asker takes them when it is ready to.
class FieldWorker {
public:
  FieldWorker() = default;
  ~FieldWorker() {
    {
      const std::lock_guard lock(mutex_);
      stopping_ = true;
    }
    asked_.notify_one();
    thread_.join();
  }
  FieldWorker(const FieldWorker &) = delete;
  FieldWorker &operator=(const FieldWorker &) = delete;
  FieldWorker(FieldWorker &&) = delete;
  FieldWorker &operator=(FieldWorker &&) = delete;

  // A field no frame draws yet, `ahead`, waits behind every field on screen.
  void ask(FieldJob job, bool ahead) {
    {
      const std::lock_guard lock(mutex_);
      (ahead ? ahead_ : jobs_).push_back(std::move(job));
    }
    asked_.notify_one();
  }

  // Glyph `glyph` of font `font`, asked ahead under `layout`, is on screen now.
  void hurry(std::uint64_t layout, std::size_t font, std::size_t glyph) {
    const std::lock_guard lock(mutex_);
    const auto at = std::ranges::find_if(ahead_, [&](const FieldJob &job) {
      return job.layout == layout && job.font == font && job.glyph == glyph;
    });
    if (at != ahead_.end()) {
      jobs_.push_back(std::move(*at));
      ahead_.erase(at);
    }
  }

  // Glyph `glyph` of font `font` is asked anew: its field not yet begun is no longer wanted.
  void forget(std::uint64_t layout, std::size_t font, std::size_t glyph) {
    const std::lock_guard lock(mutex_);
    for (std::deque<FieldJob> *queue : {&jobs_, &ahead_}) {
      std::erase_if(*queue, [&](const FieldJob &job) {
        return job.layout == layout && job.font == font && job.glyph == glyph;
      });
    }
  }

  // Whether an asked field is still to come.
  bool busy() {
    const std::lock_guard lock(mutex_);
    return drawing_ || !jobs_.empty() || !ahead_.empty();
  }

  // Forgets the asked fields not yet begun that were asked under a layout before `layout`.
  void forgetBefore(std::uint64_t layout) {
    const std::lock_guard lock(mutex_);
    for (std::deque<FieldJob> *queue : {&jobs_, &ahead_}) {
      std::erase_if(*queue, [layout](const FieldJob &job) {
        return job.layout < layout;
      });
    }
  }

  // The fields drawn since the last take; rethrows what ended the worker.
  std::vector<FieldResult> take() {
    const std::lock_guard lock(mutex_);
    if (failure_) {
      std::rethrow_exception(failure_);
    }
    return std::exchange(done_, {});
  }

private:
  void run() {
    try {
      while (true) {
        FieldJob job;
        {
          std::unique_lock lock(mutex_);
          asked_.wait(lock, [this] {
            return stopping_ || !jobs_.empty() || !ahead_.empty();
          });
          if (stopping_) {
            return;
          }
          std::deque<FieldJob> &queue = jobs_.empty() ? ahead_ : jobs_;
          job = std::move(queue.front());
          queue.pop_front();
          drawing_ = true;
        }
        std::vector<std::uint8_t> rgba = generator_.draw(job);
        const std::lock_guard lock(mutex_);
        done_.push_back({.job = std::move(job), .rgba = std::move(rgba)});
        drawing_ = false;
      }
    } catch (...) {
      const std::lock_guard lock(mutex_);
      failure_ = std::current_exception();
    }
  }

  FieldGenerator generator_; // the worker's alone once it runs
  std::mutex mutex_;
  std::condition_variable asked_;
  std::deque<FieldJob> jobs_;  // drawn by a frame
  std::deque<FieldJob> ahead_; // asked before a frame draws them
  std::vector<FieldResult> done_;
  bool drawing_ = false;
  std::exception_ptr failure_;
  bool stopping_ = false;
  std::thread thread_{[this] {
    run();
  }}; // last: started after the state it uses
};

} // namespace

class OutlineText::Builder {
public:
  void prepare(std::span<const OutlineFont> fonts) {
    if (!laidOut(fonts)) {
      layOut(fonts);
    }
  }

  void sealed(std::span<const OutlineFont> fonts,
              const DrawnGlyphs &drawn,
              const gpu::DeviceVram &vram,
              const psx::input::GlyphSet &pads,
              double texelWidth) {
    prepare(fonts);
    const bool looks = ++sealed_ % kLookEvery == 0;
    std::array<bool, kMaxOutlineFonts> draws{};
    for (std::size_t f = 0; f < fonts.size(); f++) {
      draws.at(f) = std::ranges::find(drawn.at(f), true) != drawn.at(f).end();
      if (draws.at(f)) {
        want(f, drawn.at(f));
      }
    }
    bool changed = land(fonts);
    for (std::size_t f = 0; f < fonts.size(); f++) {
      if (draws.at(f) || looks) {
        changed = read(fonts[f], f, vram, pads, texelWidth * fonts[f].texelColumns, draws.at(f)) || changed;
      }
    }
    if (changed) {
      atlas_.generation++;
      lucent::info("outline",
                   "atlas {}: {} fonts, {} fields landed, {} asked",
                   atlas_.generation,
                   fonts.size(),
                   landed_,
                   asked_);
      landed_ = 0;
      asked_ = 0;
    }
  }

  const OutlineAtlas *atlas() const {
    return atlas_.generation != 0 ? &atlas_ : nullptr;
  }

private:
  // A font no frame has drawn yet is looked for in VRAM once in this many sealed frames.
  static constexpr std::uint64_t kLookEvery = 15;
  // Fields kept past their layout, so a title that changes its fonts back finds them drawn.
  static constexpr std::size_t kKeptFields = 2048;

  // The frame draws `drawn` of font `f`: their fields come before the rest.
  void want(std::size_t f, const std::vector<bool> &drawn) {
    FontState &state = states_.at(f);
    state.wanted.resize(drawn.size());
    for (std::size_t i = 0; i < drawn.size(); i++) {
      if (drawn[i] && !state.wanted[i]) {
        state.wanted[i] = true;
        if (state.asked.contains(i)) {
          worker_.hurry(layout_, f, i);
        }
      }
    }
  }

  // Font `f`'s glyphs as VRAM and the pads now have them; whether its place in the atlas changed. `draws`: the frame
  // draws the font. Otherwise only a font no frame has drawn yet is read, once its page stands still, and a drawn one
  // for another pad's buttons.
  bool read(const OutlineFont &font,
            std::size_t f,
            const gpu::DeviceVram &vram,
            const psx::input::GlyphSet &pads,
            double texelWidth,
            bool draws) {
    FontState &state = states_.at(f);
    state.wanted.resize(font.glyphs.size());
    const double fontTexelWidth = draws || !state.built ? texelWidth : state.texelWidth;
    std::vector<char32_t> codepoints(font.glyphs.size(), psx::input::kNoGlyph);
    std::vector<std::string> icons(font.glyphs.size());
    for (std::size_t i = 0; i < font.glyphs.size(); i++) {
      const OutlineGlyph &glyph = font.glyphs[i];
      if (glyph.button == 0) {
        codepoints[i] = glyph.codepoint;
        continue;
      }
      const char32_t shown = pads.glyph(glyph.button);
      icons[i] = pads.touchIcon(shown);
      const bool own =
          pads.ownPicture(glyph.button) || (pads.family() == psx::input::PadFamily::Touch && icons[i].empty());
      codepoints[i] = glyph.padArt && own ? psx::input::kNoGlyph : shown;
    }
    const gpu::VramRect pageBox = gpu::pageRect(font.page);
    const std::span<const std::uint16_t> page = vram.settled(pageBox);
    pageWords_.resize(static_cast<std::size_t>(pageBox.width) * static_cast<std::size_t>(pageBox.height));
    vram.read(pageBox, pageWords_);
    const bool sameGlyphs = codepoints == state.codepoints && icons == state.icons;
    if (state.built && sameGlyphs && fontTexelWidth == state.texelWidth && pageWords_ == state.pageWords) {
      state.drawn = state.drawn || draws;
      return false;
    }
    if (!draws) {
      if (state.drawn && pageWords_ != state.pageWords) {
        return false;
      }
      if (!state.drawn && pageWords_ != state.glance) {
        std::swap(state.glance, pageWords_);
        return false;
      }
    }
    state.drawn = state.drawn || draws;
    std::swap(state.pageWords, pageWords_);
    std::vector<BitmapGlyph> bitmaps(font.glyphs.size());
    for (std::size_t i = 0; i < font.glyphs.size(); i++) {
      bitmaps[i] = readGlyph(font, page, font.glyphs[i]);
    }
    const auto sameIndices = [](const BitmapGlyph &a, const BitmapGlyph &b) {
      return a.indices == b.indices;
    };
    const FontLine line = font.typeset ? lineOf(font, page) : FontLine{};
    const int padHeight = padHeightOf(font, page);
    if (state.built && sameGlyphs && line == state.line && padHeight == state.padHeight &&
        fontTexelWidth == state.texelWidth && std::ranges::equal(bitmaps, state.bitmaps, sameIndices)) {
      return false;
    }
    state.bitmaps = std::move(bitmaps);
    state.codepoints = std::move(codepoints);
    state.icons = std::move(icons);
    state.line = line;
    state.padHeight = padHeight;
    state.texelWidth = fontTexelWidth;
    state.built = true;
    draw(font, f);
    return true;
  }

  struct GlyphField {
    FieldKey key;
    std::vector<std::uint8_t> rgba; // the glyph's tile, width x height texels at kFieldScale; empty without an outline
  };

  // A glyph's tile in the packed fields: the field pixel of its top-left texel, inside the gutter.
  struct Tile {
    int x = 0;
    int y = 0;
  };

  struct FontState {
    bool built = false;
    std::vector<BitmapGlyph> bitmaps;
    std::vector<char32_t> codepoints;
    std::vector<std::string> icons;       // of the touch buttons among them (GlyphSet::touchIcon)
    std::vector<std::uint16_t> pageWords; // the font's page as its bitmaps were last read
    std::vector<std::uint16_t> glance;    // and as last looked at before a frame drew it
    bool drawn = false;                   // by a frame since the atlas was laid out
    FontLine line;
    int padHeight = 0;                        // padHeightOf
    double texelWidth = 1;                    // FieldKey's
    std::map<std::size_t, GlyphField> fields; // by glyph: drawn by the worker
    std::map<std::size_t, FieldKey> asked;    // by glyph: asked of the worker and not yet landed
    std::vector<Tile> tiles;                  // by glyph
    std::vector<bool> wanted;                 // by glyph: drawn since the atlas was laid out
  };

  // A font's page, face and glyph rectangles and words, as the atlas was laid out for them.
  struct FontPlaces {
    psx::gpu::TexPage page;
    std::string textFace;
    std::vector<std::array<std::uint16_t, 4>> rects;
    std::vector<std::u32string> words;

    // Whether `font` still has this page and these rectangles.
    [[nodiscard]] bool holds(const OutlineFont &font) const {
      if (font.page.x != page.x || font.page.y != page.y || font.page.depth != page.depth ||
          font.glyphs.size() != rects.size() || font.textFace != textFace) {
        return false;
      }
      for (std::size_t i = 0; i < rects.size(); i++) {
        const OutlineGlyph &glyph = font.glyphs[i];
        if (rects[i] != std::array<std::uint16_t, 4>{glyph.u, glyph.v, glyph.width, glyph.height} ||
            words[i] != glyph.text) {
          return false;
        }
      }
      return true;
    }
  };

  static FontPlaces placesOf(const OutlineFont &font) {
    FontPlaces places{.page = font.page, .textFace = font.textFace, .rects = {}, .words = {}};
    for (const OutlineGlyph &glyph : font.glyphs) {
      places.rects.push_back({glyph.u, glyph.v, glyph.width, glyph.height});
      places.words.emplace_back(glyph.text);
    }
    return places;
  }

  // Whether the atlas is laid out for `fonts` as they stand.
  bool laidOut(std::span<const OutlineFont> fonts) const {
    if (fonts.size() != places_.size()) {
      return false;
    }
    for (std::size_t f = 0; f < fonts.size(); f++) {
      if (!places_[f].holds(fonts[f])) {
        return false;
      }
    }
    return true;
  }

  static bool isWord(const OutlineGlyph &glyph) {
    return !glyph.text.empty();
  }

  // An empty atlas for `fonts` as they stand, their word glyphs asked of the worker.
  void layOut(std::span<const OutlineFont> fonts) {
    if (fonts.size() > kMaxOutlineFonts) {
      lucent::error("outline", "a title names {} fonts, more than {}", fonts.size(), kMaxOutlineFonts);
      std::abort();
    }
    places_.clear();
    for (const OutlineFont &font : fonts) {
      places_.push_back(placesOf(font));
    }
    states_ = {};
    ++layout_;
    worker_.forgetBefore(layout_);
    layout(fonts);
    for (std::size_t f = 0; f < fonts.size(); f++) {
      for (std::size_t i = 0; i < fonts[f].glyphs.size(); i++) {
        if (isWord(fonts[f].glyphs[i])) {
          if (const FieldKey key = wordKey(fonts[f].glyphs[i]); !recall(fonts[f], f, i, key)) {
            ask(fonts[f], f, i, key, true);
          }
        }
      }
    }
  }

  // Each font's place in the index map, one under another, and each glyph's tile in shelves across the fields; every
  // glyph field and index empty.
  void layout(std::span<const OutlineFont> fonts) {
    OutlineAtlas next;
    next.scale = kFieldScale;
    next.fieldWidth = kFieldShelfWidth;
    std::size_t buttons = 0;
    int shelfX = 0;
    int shelfHeight = 0;
    for (std::size_t f = 0; f < fonts.size(); f++) {
      OutlineAtlasFont place = placeOf(fonts[f]);
      place.atlasY = next.height;
      place.lettered = std::ranges::any_of(fonts[f].glyphs, [](const OutlineGlyph &glyph) {
        return !glyph.text.empty();
      });
      next.fonts.at(f) = place;
      next.width = std::max(next.width, place.width);
      next.height += place.height;
      std::vector<Tile> &tiles = states_.at(f).tiles;
      for (const OutlineGlyph &glyph : fonts[f].glyphs) {
        const int tileWidth = (glyph.width * kFieldScale) + (2 * kFieldGutter);
        const int tileHeight = (glyph.height * kFieldScale) + (2 * kFieldGutter);
        if (shelfX + tileWidth > next.fieldWidth) {
          next.fieldHeight += shelfHeight;
          shelfX = 0;
          shelfHeight = 0;
        }
        tiles.push_back({.x = shelfX + kFieldGutter, .y = next.fieldHeight + kFieldGutter});
        shelfX += tileWidth;
        shelfHeight = std::max(shelfHeight, tileHeight);
      }
      for (const OutlineGlyph &glyph : fonts[f].glyphs) {
        const auto named = next.buttons.begin() + static_cast<std::ptrdiff_t>(buttons);
        if ((glyph.button & kFaceButtons) == 0 || std::find(next.buttons.begin(), named, glyph.button) != named) {
          continue;
        }
        if (buttons == next.buttons.size()) {
          lucent::error("outline", "fonts name more than {} face buttons", next.buttons.size());
          std::abort();
        }
        next.buttons.at(buttons++) = glyph.button;
      }
    }
    next.fieldHeight += shelfHeight;
    if (next.fieldHeight > kMaxFieldSide || next.width * 2 > kMaxFieldSide) {
      lucent::error("outline",
                    "fonts need a {}x{} field atlas and a {}x{} index map, past {} a side",
                    next.fieldWidth,
                    next.fieldHeight,
                    next.width * 2,
                    next.height,
                    kMaxFieldSide);
      std::abort();
    }
    next.fields.assign(offsetOf(0, next.fieldHeight, next.fieldWidth, 4), 0);
    next.indices.assign(offsetOf(0, next.height, next.width * 2, 4), 0);
    next.generation = atlas_.generation;
    atlas_ = std::move(next);
  }

  static FieldKey wordKey(const OutlineGlyph &glyph) {
    return {.face = glyph.face, .x1 = glyph.width, .y1 = glyph.height, .text = std::u32string(glyph.text)};
  }

  // What glyph `i` of font `f`'s field is drawn from as its bitmap was last read; none for a glyph that draws its
  // bitmap.
  std::optional<FieldKey> keyOf(const OutlineFont &font, std::size_t f, std::size_t i) const {
    const FontState &state = states_.at(f);
    const OutlineGlyph &glyph = font.glyphs[i];
    if (isWord(glyph)) {
      return wordKey(glyph);
    }
    const BitmapGlyph &bitmap = state.bitmaps[i];
    if (bitmap.empty() || state.codepoints[i] == psx::input::kNoGlyph) {
      return std::nullopt;
    }
    const OutlineFace face = glyph.button != 0 ? OutlineFace::Prompt : glyph.face;
    const std::u32string_view key =
        glyph.button != 0 ? psx::input::GlyphSet::keyLabel(state.codepoints[i]) : std::u32string_view();
    const psx::input::PadLabel pad =
        glyph.button != 0 ? psx::input::GlyphSet::padLabel(state.codepoints[i]) : psx::input::PadLabel{};
    const bool typeset = font.typeset && face == OutlineFace::Text && state.line.baseline > state.line.capTop;
    return FieldKey{.codepoint = state.codepoints[i],
                    .face = face,
                    .x0 = bitmap.x0,
                    .y0 = bitmap.y0,
                    .x1 = bitmap.x1,
                    .y1 = bitmap.y1,
                    .shadowed = bitmap.shadowed,
                    .cap = std::u32string(key.empty() ? pad.text : key),
                    .shape = pad.shape,
                    .icon = glyph.button != 0 ? state.icons[i] : std::string(),
                    .padHeight = glyph.button != 0 ? state.padHeight : 0,
                    .texelWidth = glyph.button != 0 ? state.texelWidth : 1,
                    .capTop = typeset ? state.line.capTop : 0,
                    .baseline = typeset ? state.line.baseline : 0};
  }

  // Asks the worker for glyph `i` of font `f`'s field from `key` unless it is already asked; `ahead` when no frame
  // draws it yet.
  void ask(const OutlineFont &font, std::size_t f, std::size_t i, const FieldKey &key, bool ahead) {
    const auto [at, added] = states_.at(f).asked.try_emplace(i, key);
    if (!added && at->second == key) {
      if (!ahead) {
        worker_.hurry(layout_, f, i);
      }
      return;
    }
    if (!added) {
      worker_.forget(layout_, f, i);
      at->second = key;
    }
    worker_.ask(jobOf(font, f, i, key), ahead);
    ++asked_;
  }

  // Glyph `i` of font `f`'s field for `key` from those kept; false when it has yet to be drawn.
  bool recall(const OutlineFont &font, std::size_t f, std::size_t i, const FieldKey &key) {
    const FieldJob job = jobOf(font, f, i, key);
    const auto [first, last] = kept_.equal_range(key.codepoint);
    const auto at = std::find_if(first, last, [&](const auto &field) {
      return field.second.job.sameField(job);
    });
    if (at == last) {
      return false;
    }
    states_.at(f).fields[i] = {.key = key, .rgba = at->second.rgba};
    return true;
  }

  FieldJob jobOf(const OutlineFont &font, std::size_t f, std::size_t i, const FieldKey &key) const {
    const OutlineGlyph &glyph = font.glyphs[i];
    // Fonts sharing a variable text face at other weights or widths each need their own instance.
    return {.layout = layout_,
            .font = f,
            .glyph = i,
            .key = key,
            .face = !key.cap.empty() && !psx::input::GlyphSet::arrowLabel(key.cap) ? kCapFace
                    : key.picture() != nullptr                                     ? psx::input::kPackFontFile
                    : key.face == OutlineFace::Prompt                              ? "promptfont.ttf"
                    : key.face == OutlineFace::Symbol                              ? font.symbolFace
                                                                                   : font.textFace,
            .weight = key.face == OutlineFace::Text ? font.weight : 0,
            .stretch = key.face == OutlineFace::Text ? font.stretch : 0,
            .typeset = font.typeset,
            .shadowX = font.shadowX,
            .shadowY = font.shadowY,
            .u = glyph.u,
            .v = glyph.v,
            .width = glyph.width,
            .height = glyph.height,
            .lettering = glyph.text.empty() ? OutlineLettering{} : letteringOf(font, glyph)};
  }

  // The fields the worker drew for the glyphs as they stand into their tiles; whether any landed. A font not read yet
  // keeps its fields for draw(). Fields no frame draws land together, once the last is drawn: each landing uploads the
  // atlas.
  bool land(std::span<const OutlineFont> fonts) {
    bool any = false;
    const bool busy = worker_.busy();
    std::ranges::move(worker_.take(), std::back_inserter(done_));
    const bool awaited = std::ranges::any_of(done_, [this](const FieldResult &done) {
      const std::vector<bool> &wanted = states_.at(done.job.font).wanted;
      return done.job.layout == layout_ && done.job.glyph < wanted.size() && wanted[done.job.glyph];
    });
    if (busy && !awaited) {
      return false;
    }
    for (FieldResult &done : done_) {
      const auto &[layout, f, glyph, wasKey] = std::tie(done.job.layout, done.job.font, done.job.glyph, done.job.key);
      if (layout == layout_) {
        FontState &state = states_.at(f);
        if (const auto asked = state.asked.find(glyph); asked != state.asked.end() && asked->second == wasKey) {
          state.asked.erase(asked);
        }
        const std::optional<FieldKey> key =
            state.built || isWord(fonts[f].glyphs[glyph]) ? keyOf(fonts[f], f, glyph) : std::nullopt;
        if (key && *key == wasKey) {
          landed_ += done.rgba.empty() ? 0 : 1;
          GlyphField &field = state.fields[glyph];
          field = {.key = wasKey, .rgba = done.rgba};
          if (state.built) {
            place(fonts[f], f, glyph, field);
            any = true;
          }
        }
      }
      if (kept_.size() >= kKeptFields) {
        kept_.clear();
      }
      kept_.emplace(wasKey.codepoint, std::move(done));
    }
    done_.clear();
    return any;
  }

  // Font `f`'s place in the atlas from its glyphs as last read: each glyph with its field drawn takes it, the rest
  // draw their bitmaps (a pad glyph nothing) until the worker lands theirs.
  void draw(const OutlineFont &font, std::size_t f) {
    FontState &state = states_.at(f);
    const OutlineAtlasFont &where = atlas_.fonts.at(f);
    for (int y = 0; y < where.height; y++) {
      std::fill_n(&atlas_.indices[offsetOf(0, where.atlasY + y, atlas_.width * 2, 4)], where.width * 2 * 4, 0);
    }
    for (std::size_t i = 0; i < font.glyphs.size(); i++) {
      clearTile(font.glyphs[i], state.tiles[i]);
      const std::optional<FieldKey> key = keyOf(font, f, i);
      if (!key) {
        continue;
      }
      auto field = state.fields.find(i);
      if ((field == state.fields.end() || !(field->second.key == *key)) && recall(font, f, i, *key)) {
        field = state.fields.find(i);
      }
      if (field == state.fields.end() || !(field->second.key == *key)) {
        ask(font, f, i, *key, !state.wanted[i]);
        if (font.glyphs[i].button != 0) {
          blank(font, f, i);
        }
        continue;
      }
      place(font, f, i, field->second);
    }
  }

  // A pad glyph holds an empty field until its own lands, so the retail bitmap button
  // never shows for the presents between (a PlayStation pad keeps the bitmap: it names no outline).
  void blank(const OutlineFont &font, std::size_t f, std::size_t i) {
    const OutlineGlyph &glyph = font.glyphs[i];
    const GlyphField empty{.rgba = std::vector<std::uint8_t>(static_cast<std::size_t>(glyph.width) * kFieldScale *
                                                             glyph.height * kFieldScale * 4)};
    place(font, f, i, empty);
  }

  // Glyph `i` of font `f` into the atlas from `field`: its tile and its index texels; a glyph without an outline keeps
  // its bitmap.
  void place(const OutlineFont &font, std::size_t f, std::size_t i, const GlyphField &field) {
    if (field.rgba.empty()) {
      return;
    }
    const FontState &state = states_.at(f);
    const OutlineGlyph &glyph = font.glyphs[i];
    const BitmapGlyph &bitmap = state.bitmaps[i];
    const Tile tile = state.tiles[i];
    const OutlineAtlasFont &where = atlas_.fonts.at(f);
    const int pageX0 = where.originX - (font.page.x << (2 - static_cast<int>(font.page.depth)));
    const int pageY0 = where.originY - font.page.y;
    const int glyphSlot =
        (glyph.button & kFaceButtons) != 0
            ? static_cast<int>(std::ranges::find(atlas_.buttons, glyph.button) - atlas_.buttons.begin()) + 1
            : 0;
    copyTile(glyph, tile, field.rgba);
    const bool word = !glyph.text.empty();
    const OutlineLettering style = word ? letteringOf(font, glyph) : OutlineLettering{};
    const auto inked = [&](int index) {
      return glyphInk(font, bitmap, index) && std::ranges::find(font.edgeIndices, index) == font.edgeIndices.end();
    };
    // Pad art's rings are no gradient: another family's glyph drawn over them takes one colour, the font's button ink
    // where it names one (each ring's own colour would tint one keycap beside its neighbours).
    const int padInk = font.buttonInk != 0 ? font.buttonInk : mostInked(bitmap, 0, bitmap.height, inked);
    const std::vector<int> glyphRows = glyph.padArt || (glyph.button != 0 && font.buttonInk != 0)
                                           ? std::vector<int>(static_cast<std::size_t>(bitmap.height), padInk)
                                           : rowIndices(bitmap, inked);
    const std::vector<int> shadowRows = rowIndices(bitmap, [&](int index) {
      return bitmap.shadowed && shadowTexel(font, index);
    });
    const bool cap = field.key.keyCap();
    const bool picture = field.key.picture() != nullptr;
    const CapBox capBox = cap ? capBoxOf(field.key, glyph.width, glyph.height) : CapBox{};
    const auto downCap = [&](std::size_t y) {
      return static_cast<std::uint8_t>(
          std::clamp((static_cast<double>(y) + 0.5 - capBox.top) / capBox.height, 0.0, 1.0) * 255.0);
    };
    const int mapX = glyph.u - pageX0;
    const int mapY = where.atlasY + glyph.v - pageY0;
    for (std::size_t y = 0; y < glyphRows.size(); y++) {
      for (int x = 0; x < glyph.width; x++) {
        std::uint8_t *texel =
            &atlas_.indices[offsetOf((mapX + x) * 2, mapY + static_cast<int>(y), atlas_.width * 2, 4)];
        texel[0] = static_cast<std::uint8_t>(word ? (style.fillFirst << 4) | style.fillCount : glyphRows[y]);
        texel[1] = static_cast<std::uint8_t>(word      ? style.rimIndex
                                             : cap     ? downCap(y)
                                             : picture ? glyphSlot
                                                       : shadowRows[y]);
        texel[2] = word      ? kLetteringSlot
                   : cap     ? kKeyCapSlot
                   : picture ? kPackSlot
                             : static_cast<std::uint8_t>(glyphSlot);
        texel[3] = 255;
        const int fieldX = tile.x + (x * kFieldScale);
        const int fieldY = tile.y + (static_cast<int>(y) * kFieldScale);
        texel[4] = static_cast<std::uint8_t>(fieldX & 0xFF);
        texel[5] = static_cast<std::uint8_t>(fieldX >> 8);
        texel[6] = static_cast<std::uint8_t>(fieldY & 0xFF);
        texel[7] = static_cast<std::uint8_t>(fieldY >> 8);
      }
    }
  }

  // A glyph's tile and its gutter, empty.
  void clearTile(const OutlineGlyph &glyph, Tile tile) {
    const int width = (glyph.width * kFieldScale) + (2 * kFieldGutter);
    for (int y = -kFieldGutter; y < (glyph.height * kFieldScale) + kFieldGutter; y++) {
      std::fill_n(&atlas_.fields[offsetOf(tile.x - kFieldGutter, tile.y + y, atlas_.fieldWidth, 4)], width * 4, 0);
    }
  }

  // A glyph's field into its tile, its edge pixels repeated across the gutter.
  void copyTile(const OutlineGlyph &glyph, Tile tile, std::span<const std::uint8_t> rgba) {
    const int width = glyph.width * kFieldScale;
    const int height = glyph.height * kFieldScale;
    for (int y = -kFieldGutter; y < height + kFieldGutter; y++) {
      const int row = std::clamp(y, 0, height - 1);
      for (int x = -kFieldGutter; x < width + kFieldGutter; x++) {
        const int column = std::clamp(x, 0, width - 1);
        std::copy_n(&rgba[offsetOf(column, row, width, 4)],
                    4,
                    &atlas_.fields[offsetOf(tile.x + x, tile.y + y, atlas_.fieldWidth, 4)]);
      }
    }
  }

  std::vector<FontPlaces> places_; // the fonts the atlas is laid out for
  std::uint64_t layout_ = 0;       // bumped each time the atlas is laid out again
  std::array<FontState, kMaxOutlineFonts> states_;
  std::uint64_t sealed_ = 0;
  std::vector<FieldResult> done_;             // drawn, not yet landed
  std::multimap<char32_t, FieldResult> kept_; // by codepoint: the fields drawn in this run
  std::vector<std::uint16_t> pageWords_;      // a sealed frame's read of a font's page, kept to spare the allocation
  int landed_ = 0;
  int asked_ = 0;
  OutlineAtlas atlas_;
  FieldWorker worker_;
};

OutlineText::OutlineText() : builder_(std::make_unique<Builder>()) {}

OutlineText::~OutlineText() = default;

std::string OutlineText::addFace(std::vector<std::uint8_t> font) {
  msdfgen::FreetypeHandle *freetype = msdfgen::initializeFreetype();
  msdfgen::FontHandle *read =
      freetype != nullptr ? msdfgen::loadFontData(freetype, font.data(), static_cast<int>(font.size())) : nullptr;
  // A typeset font is sized by its H (FieldGenerator::capHeight).
  msdfgen::Shape shape;
  const bool measured =
      read != nullptr &&
      msdfgen::loadGlyph(shape, read, msdfgen::unicode_t{U'H'}, msdfgen::FONT_SCALING_EM_NORMALIZED) &&
      !shape.contours.empty() && shape.getBounds().t > 0;
  if (read != nullptr) {
    msdfgen::destroyFont(read);
  }
  if (freetype != nullptr) {
    msdfgen::deinitializeFreetype(freetype);
  }
  if (!measured) {
    return {};
  }
  std::string name = "added:" + std::to_string(font.size()) + ":" + std::to_string(platform::xxh3Of(font));
  AddedFaces::one().add(name, std::move(font));
  return name;
}

void OutlineText::prepare(std::span<const OutlineFont> fonts) {
  builder_->prepare(fonts);
}

void OutlineText::sealed(std::span<const OutlineFont> fonts,
                         const DrawnGlyphs &drawn,
                         const gpu::DeviceVram &vram,
                         const psx::input::GlyphSet &pads,
                         double texelWidth) {
  builder_->sealed(fonts, drawn, vram, pads, texelWidth);
}

const OutlineAtlas *OutlineText::atlas() const {
  return builder_->atlas();
}

std::array<std::uint32_t, 4> buttonFaceColours(const OutlineAtlas &atlas, const psx::input::GlyphSet &pads) {
  std::array<std::uint32_t, 4> colours{};
  for (std::size_t slot = 0; slot < atlas.buttons.size(); slot++) {
    if (const std::optional<psx::input::FaceColour> face = pads.faceColour(atlas.buttons.at(slot))) {
      colours.at(slot) = psx::gpu::toVram555(face->red, face->green, face->blue);
    }
  }
  return colours;
}

void markGlyphs(std::span<const OutlineFont> fonts,
                const OutlineGlyphs *glyphs,
                std::span<RecordEntry> entries,
                OutlineText &text,
                const gpu::DeviceVram &vram,
                const psx::input::GlyphSet &pads,
                double texelWidth) {
  if (fonts.empty() || glyphs == nullptr) {
    return;
  }
  DrawnGlyphs drawn;
  for (std::size_t f = 0; f < fonts.size(); f++) {
    drawn.at(f).assign(fonts[f].glyphs.size(), false);
  }
  for (RecordEntry &entry : entries) {
    if (auto *primitive = std::get_if<DrawPrimitive>(&entry)) {
      primitive->outlineFont = primitive->textured ? glyphs->glyphFont(primitive->packet) : std::nullopt;
      if (primitive->outlineFont) {
        if (*primitive->outlineFont >= fonts.size()) {
          lucent::error(
              "outline", "packet {:08X} names font {} of {}", primitive->packet, *primitive->outlineFont, fonts.size());
          std::abort();
        }
        markDrawn(fonts[*primitive->outlineFont], *primitive, drawn.at(*primitive->outlineFont));
      }
    }
  }
  text.sealed(fonts, drawn, vram, pads, texelWidth);
}

} // namespace psx::present
