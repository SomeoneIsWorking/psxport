// psx::ui::MenuPrompts — the document's `<glyph button="cross"/>` prompts drawn in the glyphs of the device the
// player last pressed (psx::input::GlyphSet::menuGlyph), in the art chosen (psx::input::PromptArt): a pack's picture,
// or the key on a keycap (port-assets' keyboard set) and the button in its pad family's PromptFont glyph. Under touch
// the document is `:touch`, whose style hides the lines of prompts: a finger taps the rows.
#ifndef PSXPORT_UI_MENU_PROMPTS_H
#define PSXPORT_UI_MENU_PROMPTS_H

#include "ui_component.h"

#include <cstdint>
#include <vector>

namespace psx::input {
class GlyphSet;
struct PackGlyph;
} // namespace psx::input

namespace psx::ui {

class MenuPrompts : public Component {
public:
  // `root` is the document body; `glyphs` may be null (the prompts then stay empty).
  MenuPrompts(Rml::Element *root, const psx::input::GlyphSet *glyphs);

  // Redraws every prompt when the family changed since the last draw.
  void update() override;

private:
  struct Prompt {
    Rml::Element *element;
    std::uint16_t button;
  };
  const psx::input::GlyphSet *mGlyphs = nullptr;
  std::vector<Prompt> mPrompts;
  std::uint32_t mDrawn = 0;
  bool mEverDrawn = false;

  static void set_pack(Rml::Element *prompt, const psx::input::PackGlyph &picture);
  // The prompt's text as a keycap, or back to its style sheet's glyph.
  static void set_key_cap(Rml::Element *prompt, bool cap);
};

} // namespace psx::ui

#endif
