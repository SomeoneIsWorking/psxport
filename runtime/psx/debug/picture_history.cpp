#include "picture_history.h"

#include <lucent/log.h>

#include <algorithm>
#include <cmath>

namespace psx::debug {

bool PictureTime::uneven() const {
  return intervalMs > 0.0 && std::abs(intervalMs - plannedMs) > kUnevenMs;
}

void PictureHistory::add(const PictureTime &picture) {
  if (ring_.size() < kPictures) {
    ring_.push_back(picture);
    return;
  }
  ring_[next_] = picture;
  next_ = (next_ + 1) % kPictures;
}

std::vector<PictureTime> PictureHistory::taken() const {
  const auto oldest = ring_.begin() + static_cast<std::ptrdiff_t>(next_);
  std::vector<PictureTime> pictures(oldest, ring_.end());
  pictures.insert(pictures.end(), ring_.begin(), oldest);
  return pictures;
}

std::string pictureSummary(const std::vector<PictureTime> &pictures) {
  double shownMs = 0.0;
  double plannedMs = 0.0;
  std::vector<double> intervals;
  PictureTime worst;
  int uneven = 0;
  int late = 0;
  int held = 0;
  int dropped = 0;
  int alone = 0;
  for (const PictureTime &picture : pictures) {
    uneven += picture.uneven() ? 1 : 0;
    late += picture.lateMs > PictureTime::kUnevenMs ? 1 : 0;
    held += picture.showMs > PictureTime::kUnevenMs ? 1 : 0;
    dropped += picture.dropped ? 1 : 0;
    alone += picture.alone ? 1 : 0;
    worst.buildMs = std::max(worst.buildMs, picture.buildMs);
    worst.lateMs = std::max(worst.lateMs, picture.lateMs);
    worst.showMs = std::max(worst.showMs, picture.showMs);
    if (picture.intervalMs > 0.0) {
      shownMs += picture.intervalMs;
      plannedMs += picture.plannedMs;
      intervals.push_back(picture.intervalMs);
    }
  }
  if (intervals.empty()) {
    return "no pictures timed";
  }
  std::ranges::sort(intervals);
  const auto at = [&intervals](double share) {
    return intervals[static_cast<std::size_t>(share * static_cast<double>(intervals.size() - 1))];
  };
  const auto count = static_cast<double>(intervals.size());
  return lucent::format(
      "last {:.0f} s: {:.1f} pictures a second of {:.1f} planned; apart p50 {:.1f} p99 {:.1f} worst {:.1f} ms; "
      "{} of {} uneven; ready late {} (worst {:.1f} ms), held by the display {} (worst {:.1f} ms), in-betweens "
      "dropped for a GPU behind {}, not planned {}; worst build {:.1f} ms",
      shownMs * 1e-3,
      count * 1e3 / shownMs,
      plannedMs > 0.0 ? count * 1e3 / plannedMs : 0.0,
      at(0.50),
      at(0.99),
      intervals.back(),
      uneven,
      intervals.size(),
      late,
      worst.lateMs,
      held,
      worst.showMs,
      dropped,
      alone,
      worst.buildMs);
}

std::string pictureLines(const std::vector<PictureTime> &pictures) {
  std::string lines;
  for (const PictureTime &picture : pictures) {
    lines +=
        lucent::format("{{\"at_ms\":{:.1f},\"logic\":{},\"in_between\":{},\"interval_ms\":{:.2f},\"planned_ms\":{:.2f},"
                       "\"late_ms\":{:.2f},\"show_ms\":{:.2f},\"build_ms\":{:.2f},\"dropped\":{},\"alone\":{}",
                       picture.atMs - pictures.back().atMs,
                       picture.logic,
                       picture.inBetween,
                       picture.intervalMs,
                       picture.plannedMs,
                       picture.lateMs,
                       picture.showMs,
                       picture.buildMs,
                       picture.dropped,
                       picture.alone);
    if (picture.place.area >= 0) {
      lines += lucent::format(
          ",\"area\":{},\"place\":[{},{},{}]", picture.place.area, picture.place.x, picture.place.y, picture.place.z);
    }
    lines += "}\n";
  }
  return lines;
}

} // namespace psx::debug
