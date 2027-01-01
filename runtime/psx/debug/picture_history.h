// psx::debug::PictureHistory — how the last pictures went: when each was shown, how late, and what held it up. GpuPerf
// fills it on every run; a bug report carries it, so a player's report says where and why the picture rate fell.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace psx::debug {

// Where the player is, as the title names it: its area and the player's place there.
struct PlayerPlace {
  int area = -1; // -1: the title does not say
  int x = 0;
  int y = 0;
  int z = 0;
};

struct PictureTime {
  double atMs = 0.0;       // on the host's clock
  double intervalMs = 0.0; // since the picture before; 0 for the first of a series
  double plannedMs = 0.0;  // what that interval should have been
  double lateMs = 0.0;     // ready after its time
  double showMs = 0.0;     // handing it to the display took this
  double buildMs = 0.0;    // making its GPU work took this
  std::uint32_t logic = 0;
  bool inBetween = false;
  bool dropped = false; // an in-between beside it was skipped, the GPU being behind
  bool alone = false;   // its logic frame was planned with no in-between
  PlayerPlace place;

  // Off its time by more than a player can miss: a picture early after a late one counts too.
  static constexpr double kUnevenMs = 4.0;
  bool uneven() const;
};

class PictureHistory {
public:
  static constexpr std::size_t kPictures = 7200; // two minutes at 60 a second

  void add(const PictureTime &picture);
  // Oldest first.
  std::vector<PictureTime> taken() const;

private:
  std::vector<PictureTime> ring_;
  std::size_t next_ = 0;
};

// One line: how many pictures, their rate, and how many went wrong in which way.
std::string pictureSummary(const std::vector<PictureTime> &pictures);
// One JSON object a line; times count back from the newest picture, at 0.
std::string pictureLines(const std::vector<PictureTime> &pictures);

} // namespace psx::debug
