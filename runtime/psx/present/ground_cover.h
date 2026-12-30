// ground_cover.h — ground cover: a title's lawn, tufts of blades standing on its world, kept on the GPU and drawn there
// through each record's own camera against the scene's depth.
//
// A title builds a level's tufts once (GroundCover) and stores a CoverView for each draw: the camera it drew through
// and which of the tufts it draws, each run of them with how many of its blades. It links a CoverScene and a template
// polygon before the world geometry it lies among; the planner draws the view there as one shape, and what is drawn
// after it is tested against the depth it leaves. The CPU's work a draw is its runs, never its blades
// (docs/presentation.md, Ground cover).
#pragma once

#include "frame_record.h"
#include "scene_ring.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

namespace psx::present {

// The blades a tuft holds. A view draws the first so many of them, fewer with the distance.
inline constexpr std::uint32_t kCoverBlades = 80;

// A tuft, as cover.vert reads it (std430): its blades stand within `spread` of `root` across the ground, which climbs
// by its packed slope along x and z, and lies `farLift` higher in the title's far mesh. Colours are 0xBBGGRR, the
// ground's under it near the eye and far from it; the top byte of `far` is its blades' height as a share of the lawn's.
struct CoverTuft {
  std::array<float, 3> root{}; // world
  float spread = 0.0F;
  std::uint32_t slope = 0; // packSlope
  float farLift = 0.0F;
  std::uint32_t near = 0;
  std::uint32_t far = 0;

  // The steepest climb along either axis a tuft holds.
  static constexpr float kSteepest = 1.0F;
  [[nodiscard]] static std::uint32_t packSlope(const std::array<float, 2> &climb) { // GLSL's packSnorm2x16
    const auto half = [](float v) {
      return static_cast<std::uint32_t>(std::lround(std::clamp(v, -kSteepest, kSteepest) * 32767.0F)) & 0xFFFFU;
    };
    return half(climb[0]) | half(climb[1]) << 16U;
  }
  [[nodiscard]] std::array<float, 2> unpackSlope() const {
    return {static_cast<float>(static_cast<std::int16_t>(slope & 0xFFFFU)) / 32767.0F,
            static_cast<float>(static_cast<std::int16_t>(slope >> 16U)) / 32767.0F};
  }
};
static_assert(sizeof(CoverTuft) == 32, "cover.vert's Tuft layout");

// A level's tufts, never changed once shared: the GPU keeps them until no record holds them.
struct GroundCover {
  std::vector<CoverTuft> tufts;
};

// Tufts [first, first + count) of a view's cover, each drawn with its first `blades` blades, bent along their length
// (`curved`) or, too far off to show it, as straight triangles.
struct CoverRun {
  std::uint32_t first = 0;
  std::uint32_t count = 0;
  std::uint32_t blades = 0;
  bool curved = false;
  // The columns of the view it may reach, in its camera's drawing coordinates.
  float left = -std::numeric_limits<float>::infinity();
  float right = std::numeric_limits<float>::infinity();
};

// What one draw of a title shows of its cover: the camera, the lawn's look and the tufts it draws, nearest first. The
// feet it bends the blades under: each a world point and how hard it presses, 0 to 1.
inline constexpr std::size_t kCoverFeet = 8;
struct CoverView {
  std::shared_ptr<const GroundCover> cover;
  SceneCamera camera;         // its centre in drawing coordinates, the draw offset added when planned
  std::array<float, 3> eye{}; // world
  float nearest = 1.0F;       // view depth a drawn corner lies at or past
  float unit = 1.0F;          // the lawn's scale, world units: a blade is 5 to 13 of them high
  // Every blade stands to `whole` from the eye; past it a share that falls with the distance (coverShare), each blade
  // going at a distance of its own, and the lawn sinks into its ground toward `gone`. Blades are straight from `bent`.
  float whole = 0.0F;
  float bent = 0.0F;
  float gone = 0.0F;
  // The view depths between which the ground, and so the blades, turn from their near to their far colour.
  float fadeFrom = 0.0F;
  float fadeTo = 0.0F;
  // From view depth `farFrom` on, the title's ground is its far mesh, sorted `farBack` farther than it lies; the
  // blades stand on it there (CoverTuft::farLift), sorted alike.
  float farFrom = 0.0F;
  float farBack = 0.0F;
  float wind = 0.0F;  // the sway's phase, radians
  float sway = 0.0F;  // how far a tip sways, a share of its blade's height
  float press = 0.0F; // how far from a foot the blades part, world units
  std::array<std::array<float, 4>, kCoverFeet> feet{};
  std::vector<CoverRun> runs;
};

// The share of a tuft's blades standing at `distance` from the eye; cover.vert has the same rule for each blade.
[[nodiscard]] inline float coverShare(const CoverView &view, float distance) {
  if (distance <= view.whole) {
    return 1.0F;
  }
  const float ratio = view.whole / distance;
  return ratio * std::sqrt(ratio);
}

class CoverViews {
public:
  // Views older than this many are dropped; a record naming one draws no cover.
  static constexpr std::size_t kKept = 16;

  std::uint32_t add(CoverView view) {
    return ring_.add(std::make_shared<CoverView>(std::move(view)));
  }
  [[nodiscard]] std::shared_ptr<const CoverView> find(std::uint32_t id) const {
    return ring_.find(id);
  }

private:
  SceneRing<CoverView, kKept> ring_;
};

} // namespace psx::present
