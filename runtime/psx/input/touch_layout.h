// touch_layout.h — a title's controls on a touch screen: the buttons it needs and where they sit, a stick for the left
// thumb, and a drag for the camera.
#pragma once

#include <cstdint>
#include <span>

namespace psx::input {

enum class TouchCorner : std::uint8_t { BottomLeft, BottomRight, TopLeft, TopRight };

// The controls stand in the margins beside the 4:3 picture on a phone, clear of the title's gauges, which stay there
// while they show (psx::present::hudMargins): the stick at the left, and in the top right corner the title's pause,
// whose menu leads to the port's. The buttons for the right thumb reach further in, where a title has no gauge.
//
// One button. Its place is its centre, inwards from a corner of the safe area, in units of a normal button's width.
struct TouchButton {
  const char *id = nullptr;   // names it in the settings file; never changes
  const char *icon = nullptr; // a glyph of port-assets' touch-controls set
  std::uint16_t button = 0;   // kButton* bits; 0 opens the port's menu, for a title whose pause does not lead to it,
                              // or does `action`
  TouchCorner corner = TouchCorner::BottomRight;
  float x = 0.0F;
  float y = 0.0F;
  float size = 1.0F;
  bool look = false;            // the finger that holds it also turns the camera
  bool latch = false;           // a tap holds it until the next tap
  bool spare = false;           // off until the player adds it under Move Touch Buttons
  const char *action = nullptr; // the title's own action it holds (a KeyBinding with button 0), for Pad::actionDown
};

// Buttons empty: the framework's, a PlayStation pad. Static storage, and fixed for the title's life.
struct TouchLayout {
  std::span<const TouchButton> buttons{};
  bool look = false; // a drag beside the controls turns the title's camera, through Pad::mouseLook()
};

} // namespace psx::input
