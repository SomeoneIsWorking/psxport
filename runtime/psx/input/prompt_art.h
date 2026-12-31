// prompt_art.h — whose button pictures the prompts show ("Button Art"): a pack drawn by people, or the outlined ones
// made for the ports (PromptFont's glyphs, port-assets' keycap). One choice for every title. GlyphSet asks it for each
// prompt.
//
// The packs are glyphs of assets/rml/ButtonPrompts.ttf, which tools/prompt_font.py makes of port-assets' sets: Kenney's
// Input Prompts (CC0) and Zacksly's Button Icons and Controls (CC BY 3.0, controllers only; its keys are Kenney's). The
// touch buttons' pictures are the same in all: they are those of the buttons on the screen.
#pragma once

#include "key_layout.h"
#include "title_settings.h"

#include <cstdint>
#include <string_view>

namespace psx::input {

enum class PadFamily : std::uint8_t;

inline constexpr const char *kPackFontFile = "ButtonPrompts.ttf";
inline constexpr const char *kPackFontFamily = "Button Prompts";
// The coloured part of the pictures that have one: a d-pad's lit arm, the button meant on a mouse.
inline constexpr std::uint32_t kPackAccent = 0xE73246;

struct PackGlyph {
  std::string_view name;    // set and picture: "kenney-xbox/face_a"
  char32_t codepoint = 0;   // of the font
  std::uint32_t colour = 0; // 0xRRGGBB; white takes the prompt's own
  bool accented = false;    // its coloured part is the glyph after it, drawn on it

  [[nodiscard]] constexpr bool coloured() const {
    return colour != 0xFFFFFF;
  }
};

// The picture of a key, mouse button or controller button on a family's device in the pack chosen; null where it has
// none and with the outlined art.
const PackGlyph *packGlyph(PadFamily family, KeyCode code);
// The picture a codepoint of the font stands for; null for any other.
const PackGlyph *packGlyphAt(char32_t codepoint);

class PromptArt {
public:
  // The setting's value: Kenney, Zacksly or the outlined art.
  static long chosen();
  static const psx::game::TitleIntSetting &setting();
};

} // namespace psx::input
