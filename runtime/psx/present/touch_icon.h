// touch_icon.h — a touch button's picture (touch-ui's embedded port-assets set) as a signed distance, for a glyph's
// field: the pictures are strokes and circles, which msdfgen's outlines do not take.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace psx::present {

class TouchIcon {
public:
  // The picture `name` (TouchButton::icon), `side` units high; none, with an error line, without it.
  static std::optional<TouchIcon> load(const std::string &name, double side);

  // How far inside the picture's light shapes (x, y) lies, in units from its centre, y down, at most `reach` either
  // way.
  [[nodiscard]] double inside(double x, double y, double reach) const;

private:
  [[nodiscard]] bool inked(int x, int y) const {
    return x >= 0 && y >= 0 && x < side_ && y < side_ &&
           ink_[(static_cast<std::size_t>(y) * static_cast<std::size_t>(side_)) + static_cast<std::size_t>(x)] != 0;
  }

  int side_ = 0; // pixels
  std::vector<std::uint8_t> ink_;
};

} // namespace psx::present
