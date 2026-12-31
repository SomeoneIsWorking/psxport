// picture_warnings.h — faults a frame's record shows by itself, with the guest code that drew them (plan 0333).
#pragma once

#include <lucent/log.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

class Core;

namespace psx::present {

class FrameRecord;

// Every frame is looked at only while this channel is on; writers have names with `owners` on too.
inline constexpr lucent::Channel kPictureChannel{"picture"};

enum class PictureFault : std::uint8_t {
  NoPlace,  // a polygon on whole native pixels shakes as the camera moves; an upright rectangle is the title's 2D
  NoDepth,  // a textured polygon without depths keeps the console's flat texture walk, so its texture bends
  TooNear,  // a corner nearer than half the focal length: the GTE did not project it, so it is drawn in a wrong place
  AtLimit,  // a corner where the GTE's screen words stop: it belongs farther out
  Displaced // a corner whose word is not where its projection put it
};
inline constexpr std::size_t kPictureFaults = 5;

// What one writer drew wrong in one way on one screen. A frame counts once the fault has lasted: a surface that passes
// beside the camera has a corner it cannot project for a frame or two, and nobody sees that.
struct PictureWarning {
  PictureFault fault = PictureFault::NoPlace;
  std::uint32_t writer = 0; // guest function, 0 when unknown
  std::uint64_t screen = 0; // TitleDebugMenu::screenKey
  std::uint64_t polygons = 0;
  std::uint64_t frames = 0;
  std::uint64_t last = 0; // the last frame looked at that had it
  std::uint64_t run = 0;  // frames in a row up to that one
  // Of the run while it is too short to count.
  std::uint64_t waitingPolygons = 0;
  std::uint64_t waitingArea = 0;
  std::uint64_t area = 0; // native pixels their boxes cover inside the draw area
  // The largest one: its frame, packet and box in the display buffer.
  std::uint64_t sequence = 0;
  std::uint32_t packet = 0;
  std::uint64_t largest = 0;
  std::array<int, 4> box{}; // left, top, right, bottom
};

class PictureWarnings {
public:
  // The faults of a sealed frame; nothing while the channel is off.
  void look(Core &core, const FrameRecord &record);
  // One line per warning, the largest area first, at most `limit`.
  [[nodiscard]] std::string describe(Core &core, std::size_t limit) const;
  // Logs them, at run end.
  void report(Core &core) const;
  void clear() {
    warnings_.clear();
    frames_ = 0;
  }

private:
  std::vector<PictureWarning> warnings_;
  std::uint64_t frames_ = 0; // looked at
};

} // namespace psx::present
