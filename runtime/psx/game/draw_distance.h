// draw_distance.h — a title's draw distance increase: one percentage that scales the distances it culls and fades by.
#pragma once

#include "stepped_range.h"

#include <cstdint>

namespace psx::game {

inline constexpr psx::config::SteppedRange kDrawDistanceRange{0, 1000, 25};

// The increase, snapped onto the setting's grid: 0 is the retail distance, 100 doubles it.
class DrawDistance {
public:
  explicit DrawDistance(long percent) : percent_(kDrawDistanceRange.clamp(percent)) {
  }

  [[nodiscard]] long percent() const {
    return percent_;
  }

  [[nodiscard]] bool increased() const {
    return percent_ > 0;
  }

  // `retail` grown by the increase; the retail value itself at zero.
  [[nodiscard]] std::int64_t scale(std::int64_t retail) const {
    return retail * (100 + percent_) / 100;
  }

  // Like scale, rounded up: the size of a table stretched by the increase.
  [[nodiscard]] std::int64_t scaleUp(std::int64_t retail) const {
    return (retail * (100 + percent_) + 99) / 100;
  }

  // The retail value a grown one stands for, rounded down.
  [[nodiscard]] std::int64_t unscale(std::int64_t grown) const {
    return grown * 100 / (100 + percent_);
  }

private:
  long percent_;
};

} // namespace psx::game
