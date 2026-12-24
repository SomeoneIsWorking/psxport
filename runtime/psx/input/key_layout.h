// key_layout.h — a title's controls on keyboard, mouse and controller: its actions, and the keys and buttons that do
// them. The touch screen's are touch_layout.h.
#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace psx::input {

// A key by its SDL scancode, a mouse button from kFirstMouseButton (SDL's left, 1), a turn of the wheel, or a
// controller's button from kFirstPadButton (SDL_GamepadButton) or trigger. 0 is none.
using KeyCode = std::uint16_t;
inline constexpr KeyCode kNoKey = 0;
inline constexpr KeyCode kKeyboardCodes = 512; // SDL_SCANCODE_COUNT, so this header stays free of SDL types
inline constexpr KeyCode kMouseButtons = 5;
inline constexpr KeyCode kFirstMouseButton = kKeyboardCodes + 1;
inline constexpr KeyCode kWheelUp = kFirstMouseButton + kMouseButtons;
inline constexpr KeyCode kWheelDown = kWheelUp + 1;
inline constexpr KeyCode kKeyCodes = kWheelDown + 1;

// The controller's codes come after everything a keyboard and a mouse have.
inline constexpr KeyCode kFirstPadButton = kKeyCodes;
inline constexpr KeyCode kPadButtons = 26; // SDL_GAMEPAD_BUTTON_COUNT
inline constexpr KeyCode kPadLeftTrigger = kFirstPadButton + kPadButtons;
inline constexpr KeyCode kPadRightTrigger = kPadLeftTrigger + 1;
inline constexpr KeyCode kInputCodes = kPadRightTrigger + 1;

inline constexpr KeyCode kPadSouth = kFirstPadButton;
inline constexpr KeyCode kPadEast = kFirstPadButton + 1;
inline constexpr KeyCode kPadWest = kFirstPadButton + 2;
inline constexpr KeyCode kPadNorth = kFirstPadButton + 3;
inline constexpr KeyCode kPadBack = kFirstPadButton + 4;
inline constexpr KeyCode kPadStart = kFirstPadButton + 6;
inline constexpr KeyCode kPadLeftStick = kFirstPadButton + 7;
inline constexpr KeyCode kPadRightStick = kFirstPadButton + 8;
inline constexpr KeyCode kPadLeftShoulder = kFirstPadButton + 9;
inline constexpr KeyCode kPadRightShoulder = kFirstPadButton + 10;
inline constexpr KeyCode kPadUp = kFirstPadButton + 11;
inline constexpr KeyCode kPadDown = kFirstPadButton + 12;
inline constexpr KeyCode kPadLeft = kFirstPadButton + 13;
inline constexpr KeyCode kPadRight = kFirstPadButton + 14;

inline constexpr KeyCode kMouseLeft = kFirstMouseButton;
inline constexpr KeyCode kMouseMiddle = kFirstMouseButton + 1;
inline constexpr KeyCode kMouseRight = kFirstMouseButton + 2;

// One action: the keys and controller buttons that do it and the PSX button it presses. Several actions may press one
// button (fire, use and confirm); a prompt for the button shows the first key of the first of them that has one.
struct KeyBinding {
  const char *id = nullptr;   // names it in the settings file; never changes
  const char *name = nullptr; // what the player does, its row in the menu; none for a bare PSX button, which has no row
  std::uint16_t button = 0;   // kButton*, or 0 for an action of the title's own, read through Pad::actionDown
  std::array<KeyCode, 3> keys{};
  std::array<KeyCode, 2> pad{};
};

// A title's actions, in the menu's order. A button they leave out keeps the framework's keys and has no row; a title
// that declares none has no rows at all, since the menu names what the player does, never a PSX button.
using KeyLayout = std::span<const KeyBinding>;

} // namespace psx::input
