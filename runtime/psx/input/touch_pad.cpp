// touch_pad.cpp — see touch_pad.h.
#include "touch_pad.h"

#include "config.h"
#include "config_vars.h"
#include "host_input.h"
#include "title_settings.h"

#include <bit>
#include <lucent/log.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace psx::input {

namespace {

// A phone has no other input; a desktop shows the pad once a finger lands.
#if defined(__ANDROID__)
constexpr bool kTouchscreenPlatform = true;
#else
constexpr bool kTouchscreenPlatform = false;
#endif

using psx::config::Layer;

// The player's places, "button:corner,x,y,shown ...", x and y in hundredths of a button.
psx::config::Var<std::string> cvPlaces("touch_places", "", {lucent::cvar::Persistence::Saved, "PSXPORT_TOUCH_PLACES"});
psx::config::Var<long> cvSize("PSXPORT_TOUCH_SIZE", 100, psx::config::kSaved);
psx::config::Var<long> cvLookSpeed("PSXPORT_TOUCH_CAMERA_SPEED", 100, psx::config::kSaved);
const psx::config::Registration kRegistration{cvPlaces, cvSize, cvLookSpeed};

const std::array<psx::game::TitleIntSetting, 2> kSettings{{
    {.id = "touch_size",
     .label = "Button Size",
     .unit = "%",
     .var = &cvSize,
     .range = {.min = 70, .max = 150, .step = 10}},
    {.id = "touch_camera_speed",
     .label = "Camera Speed",
     .unit = "%",
     .var = &cvLookSpeed,
     .range = {.min = 25, .max = 300, .step = 25}},
}};

// A drag over the screen's height, in mouse counts at the usual speed: a third of a turn in a title that turns 4096
// steps a circle by one a count.
constexpr double kCountsPerHeight = 1365.0;

// Not a PSX button: opens the port's menu.
constexpr std::uint32_t kMenuAction = 1U << 16U;

// One control and the name it is saved under.
struct Named {
  std::string_view id;
  touch_ui::Control control;
};

// A PlayStation pad, for a title without controls of its own.
std::vector<Named> padControls() {
  using touch_ui::Placement;
  return {
      {"up", {1, Placement::dpad_up, "direction_up", false, kButtonUp}},
      {"right", {2, Placement::dpad_right, "direction_right", false, kButtonRight}},
      {"down", {3, Placement::dpad_down, "direction_down", false, kButtonDown}},
      {"left", {4, Placement::dpad_left, "direction_left", false, kButtonLeft}},
      {"circle", {5, Placement::action_primary, "face_circle", true, kButtonCircle}},
      {"cross", {6, Placement::action_secondary, "face_cross", true, kButtonCross}},
      {"square", {7, Placement::action_tertiary, "face_square", true, kButtonSquare}},
      {"triangle", {8, Placement::action_quaternary, "face_triangle", true, kButtonTriangle}},
      {"l1", {9, Placement::shoulder_left, "shoulder_l1", true, kButtonL1}},
      {"l2", {10, Placement::shoulder_left_2, "shoulder_l2", true, kButtonL2}},
      {"r1", {11, Placement::shoulder_right, "shoulder_r1", true, kButtonR1}},
      {"r2", {12, Placement::shoulder_right_2, "shoulder_r2", true, kButtonR2}},
      {"select", {13, Placement::menu_left, "select", true, kButtonSelect}},
      {"start", {14, Placement::menu_right, "start", true, kButtonStart}},
      {"menu", {15, Placement::top_centre, "options", true, kMenuAction}},
  };
}

touch_ui::Anchor anchorOf(TouchCorner corner) {
  switch (corner) {
  case TouchCorner::BottomLeft:
    return touch_ui::Anchor::bottom_left;
  case TouchCorner::TopLeft:
    return touch_ui::Anchor::top_left;
  case TouchCorner::TopRight:
    return touch_ui::Anchor::top_right;
  case TouchCorner::BottomRight:
    break;
  }
  return touch_ui::Anchor::bottom_right;
}

std::vector<Named> controlsOf(const TouchLayout &layout) {
  if (layout.buttons.empty()) {
    return padControls();
  }
  std::vector<Named> named;
  std::uint32_t id = 0;
  for (const TouchButton &button : layout.buttons) {
    touch_ui::Control control;
    control.id = ++id;
    control.icon = button.icon;
    control.actions = 1U << named.size(); // TouchPad names it by its place
    control.spot = touch_ui::Spot{anchorOf(button.corner), button.x, button.y, button.size};
    control.look = button.look;
    control.latch = button.latch;
    control.hidden = button.spare;
    named.push_back({button.id, control});
  }
  return named;
}

// The saved entry of `id`, or empty.
std::string_view savedPlace(std::string_view places, std::string_view id) {
  while (!places.empty()) {
    const std::string_view entry = places.substr(0, places.find(' '));
    if (entry.substr(0, entry.find(':')) == id) {
      return entry.substr(std::min(id.size() + 1, entry.size()));
    }
    places.remove_prefix(std::min(entry.size() + 1, places.size()));
  }
  return {};
}

void applyPlace(std::string_view place, touch_ui::Control &control) {
  std::array<int, 5> values{}; // corner, x, y, size, shown
  for (int &value : values) {
    const auto [end, error] = std::from_chars(place.data(), place.data() + place.size(), value);
    if (error != std::errc()) {
      return;
    }
    place.remove_prefix(std::min<std::size_t>(static_cast<std::size_t>(end - place.data()) + 1, place.size()));
  }
  const auto units = [](int hundredths) {
    return static_cast<float>(hundredths) / 100.0F;
  };
  control.hidden = values[4] == 0;
  if (values[0] >= 0 && values[0] <= 3) {
    control.spot = touch_ui::Spot{static_cast<touch_ui::Anchor>(values[0]),
                                  units(values[1]),
                                  units(values[2]),
                                  std::clamp(units(values[3]), 0.5F, 3.0F)};
  }
}

bool sameGeometry(const touch_ui::Geometry &a, const touch_ui::Geometry &b) {
  return a.output_width == b.output_width && a.output_height == b.output_height && a.display_scale == b.display_scale &&
         a.safe.left == b.safe.left && a.safe.top == b.safe.top && a.safe.right == b.safe.right &&
         a.safe.bottom == b.safe.bottom;
}

} // namespace

TouchPad::TouchPad()
    : touchSeen_(kTouchscreenPlatform), controls_(touch_ui::Config{}, [this](std::uint32_t action, bool down) {
        if (opensMenu(action)) {
          menuRequested_ = menuRequested_ || down;
          return;
        }
        held_ = down ? held_ | action : held_ & ~action;
        lucent::debug("touch", "control 0x{:04X} {}: port 1 mask 0x{:04X}", action, down ? "down" : "up", mask());
      }) {
  controls_.set_stick_sink([this](touch_ui::Point deflection) {
    stick_ = deflection;
  });
  controls_.set_look_sink([this](touch_ui::Point drag) {
    const double counts = kCountsPerHeight * static_cast<double>(kSettings[1].range.clamp(cvLookSpeed.get())) / 100.0;
    look_.x += drag.x * counts;
    look_.y += drag.y * counts;
  });
  rebuild();
}

bool TouchPad::opensMenu(std::uint32_t action) const {
  if (layout_.buttons.empty()) {
    return action == kMenuAction;
  }
  const auto place = static_cast<std::size_t>(std::countr_zero(action));
  return place < layout_.buttons.size() && layout_.buttons[place].button == 0 &&
         layout_.buttons[place].action == nullptr;
}

void TouchPad::useLayout(const TouchLayout &layout) {
  if (layout.buttons.data() != layout_.buttons.data() || layout.look != layout_.look) {
    layout_ = layout;
    rebuild();
  }
}

void TouchPad::showButtons(std::uint32_t shown) {
  controls_.set_unavailable_actions(layout_.buttons.empty() || controls_.editing() ? 0U : ~shown);
}

void TouchPad::rebuild() {
  touch_ui::Config config;
  const std::string places = cvPlaces.get();
  for (Named &named : controlsOf(layout_)) {
    applyPlace(savedPlace(places, named.id), named.control);
    config.controls.push_back(named.control);
  }
  if (!layout_.buttons.empty()) {
    config.stick = touch_ui::Spot{touch_ui::Anchor::bottom_left, 1.1F, 1.6F, 2.7F};
    config.look = layout_.look;
  }
  config.scale = static_cast<float>(kSettings[0].range.clamp(cvSize.get())) / 100.0F;
  controls_.set_config(std::move(config));
  followSetting();
}

void TouchPad::arrange() {
  touchSeen_ = true;
  menuOpen_ = false;
  followSetting();
  controls_.set_unavailable_actions(0U); // all of them can be moved, whatever the game stands at
  controls_.begin_edit([this](const touch_ui::Control &control) {
    savePlace(control);
  });
}

void TouchPad::savePlace(const touch_ui::Control &control) {
  std::string_view id;
  for (const Named &named : controlsOf(layout_)) {
    if (named.control.id == control.id) {
      id = named.id;
    }
  }
  std::string saved;
  const std::string before = cvPlaces.get();
  for (std::string_view text = before; !text.empty();) {
    const std::string_view entry = text.substr(0, text.find(' '));
    text.remove_prefix(std::min(entry.size() + 1, text.size()));
    if (entry.substr(0, entry.find(':')) != id) {
      saved += std::string(entry) + " ";
    }
  }
  const auto hundredths = [](float units) {
    return std::to_string(std::lround(units * 100.0F));
  };
  // Corner 9: at the title's own place, only taken off.
  const touch_ui::Spot spot = control.spot.value_or(touch_ui::Spot{});
  saved += std::string(id) + ":" + (control.spot ? std::to_string(static_cast<int>(spot.anchor)) : "9") + "," +
           hundredths(spot.x) + "," + hundredths(spot.y) + "," + hundredths(spot.size) + "," +
           (control.hidden ? "0" : "1");
  cvPlaces.set(saved, Layer::Value);
  psx::config::save_settings();
}

void TouchPad::resetPlaces() {
  cvPlaces.set(std::string(), Layer::Value);
  psx::config::save_settings();
  rebuild();
}

std::span<const psx::game::TitleIntSetting> TouchPad::settings() {
  return kSettings;
}

void TouchPad::setMenuOpen(bool open) {
  if (open != menuOpen_) {
    menuOpen_ = open;
    followSetting();
  }
}

void TouchPad::followSetting() {
  controls_.set_enabled(touchSeen_ && !menuOpen_ && psx::config::touch_controls());
  controls_.set_scale(static_cast<float>(kSettings[0].range.clamp(cvSize.get())) / 100.0F);
}

bool TouchPad::event(const SDL_Event &event) {
  const bool shown = visible();
  if (event.type == SDL_EVENT_FINGER_DOWN) {
    touchSeen_ = true;
    controls_.note_touch_input();
  }
  followSetting();
  // The touch that brings the buttons up presses none: the player has not seen them yet.
  if (!shown && visible()) {
    return true;
  }
  return controls_.handle_event(event);
}

std::uint16_t TouchPad::mask() const {
  if (layout_.buttons.empty()) {
    return static_cast<std::uint16_t>(~held_); // the framework's pad names its actions by their buttons
  }
  std::uint32_t buttons = 0;
  for (std::size_t place = 0; place < layout_.buttons.size(); ++place) {
    if ((held_ >> place & 1U) != 0U) {
      buttons |= layout_.buttons[place].button;
    }
  }
  return static_cast<std::uint16_t>(~buttons);
}

bool TouchPad::actionDown(std::string_view id) const {
  for (std::size_t place = 0; place < layout_.buttons.size(); ++place) {
    const char *action = layout_.buttons[place].action;
    if ((held_ >> place & 1U) != 0U && action != nullptr && action == id) {
      return true;
    }
  }
  return false;
}

void TouchPad::layOut(SDL_Window *window, int width, int height) {
  followSetting();
  touch_ui::Geometry geometry{.output_width = width,
                              .output_height = height,
                              .display_scale = 1.0F,
                              .safe = {0.0F, 0.0F, static_cast<float>(width), static_cast<float>(height)}};
  SDL_Rect safe{};
  int windowWidth = 0;
  int windowHeight = 0;
  if (window != nullptr && SDL_GetWindowSafeArea(window, &safe) &&
      SDL_GetWindowSize(window, &windowWidth, &windowHeight) && windowWidth > 0 && windowHeight > 0) {
    // The safe area is in window points; the controls draw in output pixels.
    const float sx = static_cast<float>(width) / static_cast<float>(windowWidth);
    const float sy = static_cast<float>(height) / static_cast<float>(windowHeight);
    geometry.display_scale = SDL_GetWindowDisplayScale(window);
    geometry.safe = {static_cast<float>(safe.x) * sx,
                     static_cast<float>(safe.y) * sy,
                     static_cast<float>(safe.x + safe.w) * sx,
                     static_cast<float>(safe.y + safe.h) * sy};
  }
  if (!sameGeometry(geometry, geometry_)) {
    geometry_ = geometry;
    controls_.set_geometry(geometry_);
  }
}

} // namespace psx::input
