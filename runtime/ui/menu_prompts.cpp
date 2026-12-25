#include "menu_prompts.h"

#include "glyph_set.h"
#include "host_input.h"
#include "rml_text.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/StringUtilities.h>
#include <lucent/log.h>

#include <array>
#include <string>
#include <string_view>
#include <utility>

namespace psx::ui {
namespace {

// port-assets' cap.svg, in ems of its lettering: the same colours, edge and corners, lettered in the set's own face.
constexpr std::array<std::pair<const char *, const char *>, 14> kKeyCap{{
    {"display", "inline-block"},
    {"box-sizing", "border-box"},
    {"font-family", "Noto Sans"},
    {"font-weight", "bold"},
    {"font-size", "0.8em"},
    {"font-effect", "none"},
    {"color", "#101014"},
    {"line-height", "1.45em"},
    {"min-width", "1.7em"},
    {"padding", "0em 0.35em"},
    {"text-align", "center"},
    {"border", "0.12em #3A3A3E"},
    {"border-radius", "0.28em"},
    {"decorator", "vertical-gradient(#FFFFFF #D0D0D4)"},
}};
// The properties the shorthands above set.
constexpr std::array<const char *, 12> kLongForms{"border-top-width",
                                                  "border-right-width",
                                                  "border-bottom-width",
                                                  "border-left-width",
                                                  "border-top-color",
                                                  "border-right-color",
                                                  "border-bottom-color",
                                                  "border-left-color",
                                                  "padding-top",
                                                  "padding-right",
                                                  "padding-bottom",
                                                  "padding-left"};
constexpr std::array<const char *, 4> kCorners{
    "border-top-left-radius", "border-top-right-radius", "border-bottom-right-radius", "border-bottom-left-radius"};

} // namespace

MenuPrompts::MenuPrompts(Rml::Element *root, const psx::input::GlyphSet *glyphs) : Component(root), mGlyphs(glyphs) {
  Rml::ElementList prompts;
  root->GetElementsByTagName(prompts, "glyph");
  for (Rml::Element *prompt : prompts) {
    const std::string name = rmlAttributeText(*prompt, "button", "");
    const std::uint16_t button = psx::input::buttonNamed(name);
    if (button == 0) {
      lucent::error("rmlui", "menu prompt button=\"{}\" names no PSX button; it shows nothing", name);
      continue;
    }
    mPrompts.push_back({prompt, button});
  }
}

void MenuPrompts::update() {
  if (mGlyphs == nullptr || (mEverDrawn && mGlyphs->generation() == mDrawn)) {
    return;
  }
  mEverDrawn = true;
  mDrawn = mGlyphs->generation();
  root()->SetPseudoClass("touch", mGlyphs->family() == psx::input::PadFamily::Touch);
  for (const Prompt &prompt : mPrompts) {
    const char32_t glyph = mGlyphs->menuGlyph(prompt.button);
    const std::u32string_view key = psx::input::GlyphSet::keyLabel(glyph);
    std::string text;
    for (const char32_t letter :
         key.empty() ? std::u32string_view(&glyph, glyph == psx::input::kNoGlyph ? 0 : 1) : key) {
      text += Rml::StringUtilities::ToUTF8(static_cast<Rml::Character>(letter));
    }
    set_key_cap(prompt.element, !key.empty());
    if (psx::input::GlyphSet::arrowLabel(key)) {
      prompt.element->SetProperty("font-family", "PromptFont");
    }
    set_text(prompt.element, text);
  }
}

void MenuPrompts::set_key_cap(Rml::Element *prompt, bool cap) {
  for (const auto &[name, value] : kKeyCap) {
    if (cap) {
      prompt->SetProperty(name, value);
    } else {
      prompt->RemoveProperty(name);
    }
  }
  if (!cap) {
    for (const char *name : kLongForms) {
      prompt->RemoveProperty(name);
    }
    for (const char *name : kCorners) {
      prompt->RemoveProperty(name);
    }
  }
}

} // namespace psx::ui
