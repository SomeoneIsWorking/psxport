// touch_pad.h — psx::input::TouchPad: the controls on a touchscreen (shared touch-ui), held into port 1: the title's
// own (GameRuntime::touchLayout) or a PSX pad, at the places and the size the player gave them.
#pragma once

#include "camera_stick.h"
#include "mouse_look.h"
#include "touch_layout.h"
#include <SDL3/SDL.h>

#include <touch_ui/touch_ui.h>

#include <cstdint>
#include <span>
#include <string_view>
#include <utility>

namespace psx::input {

class TouchPad {
public:
  TouchPad();

  // A finger the pad shows for is the pad's: it reaches neither the overlay nor the game.
  bool event(const SDL_Event &event);
  // A physical controller in use hides the pad until the next touch.
  void noteController() {
    controls_.note_controller_input();
  }
  // The controls of the title being played.
  void useLayout(const TouchLayout &layout);
  // The title layout's buttons that mean something now, a bit for each by its place in the layout; the rest are away.
  void showButtons(std::uint32_t shown);
  // While the overlay's menu is open its rows take the fingers, and the controls are away.
  void setMenuOpen(bool open);
  // Port 1's held buttons, active-low.
  std::uint16_t mask() const;
  // Whether a held button does the title's own action `id`.
  [[nodiscard]] bool actionDown(std::string_view id) const;
  // The thumb's stick, -1..1, right and down positive.
  touch_ui::Point stick() const {
    return stick_;
  }
  // The camera drag since the last take, in the counts a mouse would have moved.
  MouseMotion takeLook() {
    return std::exchange(look_, {});
  }
  // The button that opens the port's menu was pressed.
  bool takeMenuRequest() {
    return std::exchange(menuRequested_, false);
  }
  // This process has seen a touchscreen.
  bool seen() const {
    return touchSeen_;
  }
  // The player drags the buttons to new places and taps them off or on, until the check mark; saved.
  void arrange();
  // The title's own places again.
  void resetPlaces();
  static std::span<const psx::game::TitleIntSetting> settings();
  // Place the controls for `window`'s output of `width` x `height` pixels and its safe area.
  void layOut(SDL_Window *window, int width, int height);
  // Whether the last layout has controls to draw.
  bool visible() const {
    return controls_.visible();
  }
  // Over the presented frame, inside `painter`'s open frame.
  void draw(touch_ui::Painter &painter) {
    controls_.present(painter);
  }

private:
  // Shown while the player's setting allows it and this process has seen a touchscreen.
  void followSetting();
  // The title's layout with the player's places.
  void rebuild();
  [[nodiscard]] bool opensMenu(std::uint32_t action) const;
  void savePlace(const touch_ui::Control &control);

  std::uint32_t held_ = 0; // the actions of the held controls
  TouchLayout layout_;
  touch_ui::Point stick_{};
  MouseMotion look_{};
  bool menuRequested_ = false;
  bool menuOpen_ = false;
  bool touchSeen_;
  touch_ui::Geometry geometry_{};
  touch_ui::Controls controls_;
};

} // namespace psx::input
