// glyph_set.h — psx::input::GlyphSet: the button glyphs of the pad in the player's hand.
//
// The device the player last pressed on names the family: the keyboard, or an SDL gamepad whose type picks
// Xbox, PlayStation or Nintendo art (an unrecognised pad reads as Xbox, SDL's own positional naming). Each PSX
// button maps to that family's glyph through the binding HostInput reads the device with, so a prompt shows the
// control that presses the button, and in the family's face colour where it prints one. Glyphs are codepoints of
// the packs' font (prompt_art.h) or, with the outlined art and for what the pack lacks, of PromptFont
// (assets/rml/promptfont.ttf, SIL OFL 1.1). Played by touch, a button's glyph is the picture of the touch
// button that presses it (touchIcon).
// HostInput owns the one instance; nothing else reads the pad type.
#pragma once

#include "key_map.h"
#include "prompt_art.h"
#include "touch_layout.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace psx::input {

enum class PadFamily : std::uint8_t { Keyboard, Xbox, PlayStation, Nintendo, Touch };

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
  // Changes whenever the family, a key or the art does, so a UI rebuilds its prompts only then.
  std::uint32_t generation() const {
    return ((generation_ + keys_.generation()) * 4U) + static_cast<std::uint32_t>(PromptArt::chosen());
  }
  // The codepoint of one PSX button bit (kButton*, active high) for the active family; kNoGlyph
  // for a bit that is not one bound button.
  char32_t glyph(std::uint16_t button) const;
  // The same for the port's own menus, whose confirm and back do not move with the game's keys.
  char32_t menuGlyph(std::uint16_t button) const;
  // Whether the game's own picture of a button is the control that presses it: a PlayStation pad with that button where
  // the PlayStation has it, not moved to another by the title or the player.
  bool ownPicture(std::uint16_t button) const;
  // The letters on the keycap a keyboard glyph stands for, for a prompt that draws the cap itself; empty for any other.
  static std::u32string_view keyLabel(char32_t glyph);
  // The shape and letters of the pad button a glyph stands for, for a prompt that draws the button itself; no shape for
  // a button without letters.
  static PadLabel padLabel(char32_t glyph);
  // Whether a key label is an arrow, which PromptFont draws; the key lettering has none.
  static constexpr bool arrowLabel(std::u32string_view label) {
    return !label.empty() && label.front() >= 0x2190 && label.front() <= 0x2193;
  }
  // The picture (TouchButton::icon) a glyph of the touch family stands for; empty for any other.
  std::string_view touchIcon(char32_t glyph) const;
  // The control that presses a PSX button by the name the device in use gives it: "Space", "LB", "Jump"; empty for
  // none.
  std::string controlName(std::uint16_t button) const;
  // A controller button by the name printed on the last controller used: "LB", "R1".
  std::string padName(KeyCode code) const;
  // The colour the active family prints one PSX button's face in, none where the game's own colour stands.
  std::optional<FaceColour> faceColour(std::uint16_t button) const;

  // A key went down: the keyboard's glyphs.
  void noteKeyboard();
  // A gamepad of SDL_GamepadType `sdlType` was pressed or opened.
  void noteGamepad(int sdlType);
  // A finger landed while the touch buttons show.
  void noteTouch();
  // The touch buttons of the title being played, and those that mean something now (TouchPad::showButtons).
  void useTouch(const TouchLayout &layout, std::uint32_t shown);

private:
  void setFamily(PadFamily family, int sdlType);
  // The place in the layout of the touch button that presses `button`: one the player sees before one put away.
  std::optional<std::size_t> touchPlace(std::uint16_t button) const;
  // The glyph of a key, or of a button of an SDL_GamepadType, in the art chosen.
  static char32_t keyShown(KeyCode key);
  static char32_t padShown(int sdlType, KeyCode code);

  const KeyMap &keys_;
  PadFamily family_ = PadFamily::Keyboard;
  int sdlType_ = 0; // SDL_GamepadType of the last gamepad, which labels its face buttons
  std::uint32_t generation_ = 0;
  TouchLayout touch_;
  std::uint32_t touchShown_ = 0;
};

} // namespace psx::input
