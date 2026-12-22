// ground_cover.h — ground cover: a title's triangles standing on its world (grass blades), built in immutable pieces
// and kept on the GPU, projected there through each record's own camera and drawn where the record's CoverRun entries
// name.
//
// A title stores a CoverView for each draw (the camera it drew through, the pieces and cells it draws from), and links
// a CoverScene, its texture groups' template polygons, then a CoverRun into each ordering-table bin it draws cover in:
// the CPU's work a draw is its cells and runs, never its triangles (docs/presentation.md, Ground cover).
#pragma once

#include "frame_record.h"
#include "scene_ring.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace psx::present {

// A triangle of cover, as cover.vert reads it (std430). Each corner stands at base + rise * grown, where grown runs
// from 1 at `whole` shares of the view's reach from the eye to the anchor, down to 0 at `gone` shares of it; at 0 the
// triangle is not drawn.
struct CoverCorner {
  std::array<float, 3> base{}; // world
  std::uint32_t colour = 0;    // 0xBBGGRR, 0x80 the texel as is
  std::array<float, 3> rise{}; // world
  std::uint32_t texel = 0;     // v << 8 | u in its group's texture page
};

struct CoverTriangle {
  std::array<float, 3> anchor{}; // world
  float whole = 0.0F;
  float gone = 1.0F;
  std::uint32_t group = 0; // its texture group (CoverScene)
  std::array<std::uint32_t, 2> unused{};
  std::array<CoverCorner, 3> corners{};
};
static_assert(sizeof(CoverTriangle) == 128, "cover.vert's Triangle layout");

// A piece of cover, never changed once shared: the GPU keeps each piece a record draws until no record holds it.
struct GroundCover {
  std::vector<CoverTriangle> triangles;
};

// A run of the cover's triangles a view draws from: [first, first + count) of its view's covers[cover].triangles.
struct CoverCell {
  std::uint32_t cover = 0;
  std::uint32_t first = 0;
  std::uint32_t count = 0;
};

// What one draw of a title shows of its cover: the camera, the pieces it draws from, and the cells it draws from them,
// in the order a CoverRun draws them (farthest first). The feet a view bends its cover under: each a world point and
// how hard it presses, 0 to 1.
inline constexpr std::size_t kCoverFeet = 8;
struct CoverView {
  std::vector<std::shared_ptr<const GroundCover>> covers;
  SceneCamera camera;         // its centre in drawing coordinates, the draw offset added when planned
  std::array<float, 3> eye{}; // world
  float reach = 1.0F;         // world units the triangles' whole and gone shares are of
  float nearest = 1.0F;       // view depth each corner of a drawn triangle lies at or past
  float nearer = 0.0F;        // view units a tested CoverRun's depths are brought nearer by
  std::vector<CoverCell> cells;
  // Motion: the sway's phase (radians), its amplitude and a blade's reach to a foot, all in world units shares of a
  // tip's height; and the feet a blade within `bend` world units of leans away from and sinks under.
  std::array<float, 4> wind{}; // phase, sway amplitude (a share of a tip's height), unused, unused
  std::array<float, 4> bend{}; // radius a foot parts the cover to, lean share, sink share, unused
  std::array<std::array<float, 4>, kCoverFeet> feet{};
};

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
