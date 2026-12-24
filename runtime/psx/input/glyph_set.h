// glyph_set.h — psx::input::GlyphSet: the button glyphs of the pad in the player's hand.
//
// The device the player last pressed on names the family: the keyboard, or an SDL gamepad whose type picks
// Xbox, PlayStation or Nintendo art (an unrecognised pad reads as Xbox, SDL's own positional naming). Each PSX
// button maps to that family's glyph through the binding HostInput reads the device with, so a prompt shows the
// control that presses the button, and in the family's face colour where it prints one. Glyphs are PromptFont
// codepoints (assets/rml/promptfont.ttf, SIL OFL 1.1).
// HostInput owns the one instance; nothing else reads the pad type.
#pragma once

#include "key_map.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace psx::input {

enum class PadFamily : std::uint8_t { Keyboard, Xbox, PlayStation, Nintendo };

inline constexpr char32_t kNoGlyph = 0;

// The body a pad button with letters on it is drawn with.
enum class PadShape : std::uint8_t { None, Disc, Bumper, Trigger };
struct PadLabel {
  PadShape shape = PadShape::None;
  std::u32string_view text;
};

struct FaceColour {
  std::uint8_t red = 0;
  std::uint8_t green = 0;
  std::uint8_t blue = 0;
};

// The Xbox face buttons' colours; PlayStation and Nintendo prompts keep the game's own.
inline constexpr FaceColour kXboxA{.red = 0x5C, .green = 0xB8, .blue = 0x3C};
inline constexpr FaceColour kXboxB{.red = 0xE0, .green = 0x3C, .blue = 0x32};
inline constexpr FaceColour kXboxX{.red = 0x2E, .green = 0x6E, .blue = 0xE0};
inline constexpr FaceColour kXboxY{.red = 0xF0, .green = 0xC0, .blue = 0x1E};

std::string_view padFamilyName(PadFamily family);

class GlyphSet {
public:
  explicit GlyphSet(const KeyMap &keys) : keys_(keys) {}
  PadFamily family() const {
    return family_;
  }
  // Changes whenever the family or a key does, so a UI rebuilds its prompts only then.
  std::uint32_t generation() const {
    return generation_ + keys_.generation();
  }
  // The PromptFont codepoint of one PSX button bit (kButton*, active high) for the active family; kNoGlyph
  // for a bit that is not one bound button.
  char32_t glyph(std::uint16_t button) const;
  // The same for the port's own menus, whose confirm and back do not move with the game's keys.
  char32_t menuGlyph(std::uint16_t button) const;
  // The letters on the keycap a keyboard glyph stands for, for a prompt that draws the cap itself; empty for any other.
  static std::u32string_view keyLabel(char32_t glyph);
  // The shape and letters of the pad button a glyph stands for, for a prompt that draws the button itself; no shape for
  // a button without letters.
  static PadLabel padLabel(char32_t glyph);
  // Whether a key label is an arrow, which PromptFont draws; the key lettering has none.
  static constexpr bool arrowLabel(std::u32string_view label) {
    return !label.empty() && label.front() >= 0x2190 && label.front() <= 0x2193;
  }
  // A controller button by the name printed on the last controller used: "LB", "R1".
  std::string padName(KeyCode code) const;
  // The colour the active family prints one PSX button's face in, none where the game's own colour stands.
  std::optional<FaceColour> faceColour(std::uint16_t button) const;

  // A key went down: the keyboard's glyphs.
  void noteKeyboard();
  // A gamepad of SDL_GamepadType `sdlType` was pressed or opened.
  void noteGamepad(int sdlType);

private:
  void setFamily(PadFamily family, int sdlType);

  const KeyMap &keys_;
  PadFamily family_ = PadFamily::Keyboard;
  int sdlType_ = 0; // SDL_GamepadType of the last gamepad, which labels its face buttons
  std::uint32_t generation_ = 0;
};

} // namespace psx::input
