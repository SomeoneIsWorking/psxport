// outline_text.h — a title's bitmap font drawn from outline fonts at the target's resolution (plan 0207).
//
// The title names its fonts (OutlineFont: a page and its glyph rectangles) and, for each packet its text drawers
// filled with glyphs, the font it drew from (OutlineGlyphs). Each sealed frame that drew such packets brings the
// atlas up to date with those fonts' glyphs in VRAM and the pad family in the player's hand: every glyph gets its
// codepoint's outline, fitted to the box of its own bitmap glyph or typeset on the font's line, as a multi-channel
// distance field (msdfgen), and keeps the bitmap's CLUT indices for its colours. A word glyph is lettering: its text
// drawn whole from the text face into the glyph's rectangle, shaded by its OutlineLettering. Fields are drawn on
// a worker thread: a word glyph's, which needs nothing of its bitmap, from the first sealed frame that names its font,
// any other's from when its font's page lies still in VRAM. A glyph draws its bitmap until its field lands in the atlas
// at a later sealed frame. The record rasterizer samples the atlas for those packets' primitives (kOpOutline) instead
// of VRAM, so a glyph keeps its ordering-table slot, its widescreen place and its replay.
#pragma once

#include "device_vram.h"
#include "frame_record.h"
#include "vram_pixel.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace psx::input {
class GlyphSet;
}

namespace psx::present {

enum class OutlineFace : std::uint8_t {
  Text,   // the title's text face (OutlineFont::textFace)
  Symbol, // the title's symbol face (OutlineFont::symbolFace)
  Prompt, // PromptFont, the face of the pad glyphs
};

// How a word glyph is lettered: each letter shades down its own height through `fillCount` consecutive CLUT indices
// (at most 15 of a 4bpp row's) from `fillFirst`, inside a rim `rimWidth` texels wide in `rimIndex` that also takes the
// drop shadow (OutlineFont::shadowX, shadowY). The letters lean `lean` texels right for each texel up. The shade runs
// as the depth down the letter to the power `gloss`: above 1 the first indices hold longer, a highlight across the
// letter's top. A `bevel` lights the letters from the upper left: the shade falls by `fall` from top to bottom, and by
// `bevel` more toward each stroke's right and lower edges.
struct OutlineLettering {
  int fillFirst = 0;
  int fillCount = 0;
  int rimIndex = 0;
  double rimWidth = 0;
  double lean = 0;
  double gloss = 1;
  double fall = 1;
  double bevel = 0;

  bool operator==(const OutlineLettering &) const = default;
};

// One glyph of a font page: the rectangle its text drawer samples, in texels of the page, and what it shows:
// `codepoint` of `face`, or the glyph of PSX button `button` (kButton*) for the pad the player holds: under the
// keyboard a key in its own colours (port-assets' cap.svg in the outlined art), and played by touch a round cap with
// the picture of the touch button.
struct OutlineGlyph {
  std::uint16_t u = 0;
  std::uint16_t v = 0;
  std::uint16_t width = 0;
  std::uint16_t height = 0;
  char32_t codepoint = 0;
  OutlineFace face = OutlineFace::Text;
  std::uint16_t button = 0;
  // The bitmap is the PlayStation button itself in colours one outline cannot carry: under a PlayStation pad it
  // draws as the bitmap, as does one no touch button presses under touch.
  bool padArt = false;
  // A word glyph: this text from `face` fills the rectangle as lettering, whatever the bitmap holds.
  std::u32string_view text;
  const OutlineLettering *lettering = nullptr; // a word glyph's own, the font's where null
};

// Equal cells across a page from (u, v), `columns` a row, numbered row-major: one way to name a font's glyphs.
struct OutlineGrid {
  int u = 0;
  int v = 0;
  int cellWidth = 0;
  int cellHeight = 0;
  int columns = 0;

  [[nodiscard]] constexpr OutlineGlyph glyph(int cell, char32_t codepoint, OutlineFace face = OutlineFace::Text) const {
    return {.u = static_cast<std::uint16_t>(u + ((cell % columns) * cellWidth)),
            .v = static_cast<std::uint16_t>(v + ((cell / columns) * cellHeight)),
            .width = static_cast<std::uint16_t>(cellWidth),
            .height = static_cast<std::uint16_t>(cellHeight),
            .codepoint = codepoint,
            .face = face};
  }
  [[nodiscard]] constexpr OutlineGlyph button(int cell, std::uint16_t psxButton, bool padArt = false) const {
    OutlineGlyph named = glyph(cell, 0, OutlineFace::Prompt);
    named.button = psxButton;
    named.padArt = padArt;
    return named;
  }
};

// A bitmap font of a title as its text drawer samples it.
struct OutlineFont {
  psx::gpu::TexPage page; // indexed
  std::span<const OutlineGlyph> glyphs;
  const char *textFace = "";   // asset file under assets/rml, or an added face (OutlineText::addFace)
  double weight = 0;           // the text face's wght axis, 0 for its default
  double stretch = 0;          // the text face's wdth axis, 0 for its default
  const char *symbolFace = ""; // asset file under assets/rml, for glyphs the text face lacks
  // Whether the text face is set at its own size and proportions rather than fitted to each bitmap glyph's ink: its
  // capitals as tall as the bitmap's and every glyph on the bitmap's baseline (the rows most capitals and digits top
  // out at and stand on), its advance centred in the cell; a glyph too wide for the cell comes from a narrower
  // `stretch`, and a descender too deep for it is shortened. Other faces' glyphs keep their proportions at their ink's
  // height, centred on it. Either stays inside the cell left of its shadow.
  bool typeset = false;
  // The CLUT indices of the drop shadow the bitmap glyphs carry, and the texels it lies right of and below its glyph.
  // A glyph holding only those indices has no shadow.
  std::span<const int> shadowIndices;
  // The CLUT indices the bitmap glyphs blend their edges in: ink, but never a row's colour.
  std::span<const int> edgeIndices;
  int shadowX = 0;
  int shadowY = 0;
  // The CLUT index every button glyph drawn from an outline takes, so the buttons of one prompt share one colour
  // rather than each ring's own; 0 keeps the index most of the button's own bitmap holds.
  int buttonInk = 0;
  OutlineLettering lettering; // for its word glyphs
  // Display columns its drawers give one texel, so a pad button stays round where they stretch the picture.
  double texelColumns = 1;
};

// The fonts a title's text drawers sample, at most this many (record_raster_setup.h kRecordOutlineFonts).
inline constexpr std::size_t kMaxOutlineFonts = 8;

// The glyphs of each font (by OutlineFont::glyphs index) a sealed frame drew.
using DrawnGlyphs = std::array<std::vector<bool>, kMaxOutlineFonts>;

// A title's naming of the packets that drew its fonts' glyphs.
class OutlineGlyphs {
public:
  virtual ~OutlineGlyphs() = default;
  // Asked as the draw that linked it has just run: the font (an index into GameRuntime::outlineFonts) whose glyph the
  // ordering-table packet at `packet` draws, or none.
  [[nodiscard]] virtual std::optional<std::uint8_t> glyphFont(std::uint32_t packet) const = 0;
};

// Where one font lies in the index map: its page texels from `originX`, `originY` (in texels of the page's mode
// across VRAM), `width` x `height`, at index texel (0, atlasY).
struct OutlineAtlasFont {
  int originX = 0;
  int originY = 0;
  int width = 0;
  int height = 0;
  int atlasY = 0;
  bool lettered = false; // it has word glyphs
};

// What record.frag samples for kOpOutline. `indices` maps the fonts' page boxes, one under another, two pixels a
// texel: the first R and G the CLUT indices of its row of the bitmap glyph and of its shadow, B a face button's slot
// in `buttons` plus one (any other button draws in the glyph's own ink, 0), A 255 where a named glyph's field lies (a
// texel without one draws from VRAM); the second the field pixel in `fields` of the texel's top-left, x then y, 16 bits
// each, low byte first. `fields` packs one tile a glyph, `scale` pixels a texel: RGB a multi-channel distance field of
// the glyph, A the field of its shadow (the glyph's own, shifted by the shadow's offset; of a
// pad button without one, its body, dark behind its letters: shadow index 0). A word glyph's texels have B
// kLetteringSlot, G the rim's index and R its fill run, OutlineLettering's fillFirst << 4 | fillCount; its tile has R
// the distance field of its letters, G of their rim (the letters and their shadow, widened by the rim), B how far down
// its own letter each pixel lies, 0 to 1. A keyboard key's or touch button's texels have B kKeyCapSlot and G how far
// down its cap they lie, 0 to 255; its tile has R the distance field of its letters or picture, G of the cap's face and
// B of the whole cap. A pack picture's (psx::input::PromptArt) have B kPackSlot and G the button's slot in
// `buttons` plus one; its tile has R the distance field of its shape, G of its coloured part and B of its silhouette.
inline constexpr std::uint8_t kLetteringSlot = 255;
inline constexpr std::uint8_t kKeyCapSlot = 254;
inline constexpr std::uint8_t kPackSlot = 253;

struct OutlineAtlas {
  int scale = 0;
  int width = 0; // texels of the index map
  int height = 0;
  int fieldWidth = 0; // pixels of the packed fields
  int fieldHeight = 0;
  std::array<OutlineAtlasFont, kMaxOutlineFonts> fonts{};
  std::array<std::uint16_t, 4> buttons{}; // each face button the fonts' glyphs show, in font and glyph order
  std::vector<std::uint8_t> fields;       // RGBA8, fieldWidth x fieldHeight
  std::vector<std::uint8_t> indices;      // RGBA8, 2 * width x height
  std::uint64_t generation = 0;
};

class OutlineText {
public:
  OutlineText();
  ~OutlineText();
  OutlineText(const OutlineText &) = delete;
  OutlineText &operator=(const OutlineText &) = delete;

  // A font file's bytes as a face an OutlineFont may name; its name, empty when FreeType does not read it. The same
  // bytes keep one name for the run.
  static std::string addFace(std::vector<std::uint8_t> font);

  // Asks the worker for the word glyphs of `fonts` before the first sealed frame; nothing once asked.
  void prepare(std::span<const OutlineFont> fonts);
  // A frame was sealed and drew the glyphs `drawn` names, or none: the atlas takes the fields the worker has drawn and
  // asks it for every glyph of a font whose field it lacks in `vram` and the pad family of `pads`, those drawn so far
  // first. A font is read as soon as its page lies still in VRAM, so its fields are there before its first text; a
  // glyph without its field draws its bitmap. Never waits on the worker. `texelWidth` is a texel's width on screen in
  // its heights, by which buttons keep their shape.
  void sealed(std::span<const OutlineFont> fonts,
              const DrawnGlyphs &drawn,
              const gpu::DeviceVram &vram,
              const psx::input::GlyphSet &pads,
              double texelWidth);
  // Null until a font's atlas is built.
  [[nodiscard]] const OutlineAtlas *atlas() const;

private:
  class Builder;
  std::unique_ptr<Builder> builder_;
};

// The face colour of each of `atlas`'s button slots in the family of `pads`, as a VRAM halfword without its
// semi-transparency bit; 0 where the game's own colour stands.
std::array<std::uint32_t, 4> buttonFaceColours(const OutlineAtlas &atlas, const psx::input::GlyphSet &pads);

// Tags the primitives among a sealed frame's `entries` whose packets `glyphs` names with their font and hands the frame
// to `text` (OutlineText::sealed). Nothing without both fonts and naming.
void markGlyphs(std::span<const OutlineFont> fonts,
                const OutlineGlyphs *glyphs,
                std::span<RecordEntry> entries,
                OutlineText &text,
                const gpu::DeviceVram &vram,
                const psx::input::GlyphSet &pads,
                double texelWidth);

} // namespace psx::present
