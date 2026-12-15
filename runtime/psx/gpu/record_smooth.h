// record_smooth.h — smooth geometry (plan 0223): a record's faceted models drawn as curved PN-AEN triangles. A
// record's 3D polygons are welded by model and vertex word into meshes in view space (the vertices' unrounded places,
// depths and projections), across draw sites (a model's quads and triangles come from different ones) and texture
// seams; each vertex corner takes the normal of its faces that turn less than the crease angle, and each edge gets the
// cubic both its faces share, so welded edges meet without cracks. A crease or a mesh with no curve stays as drawn.
#pragma once

#include "depth_test.h"
#include "frame_record.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace psx::gpu {

// How a present smooths its record's geometry.
struct RecordSmooth {
  bool on = false;
  float creaseCos = 0.0F; // an edge whose faces turn further than this cosine apart stays hard
  // The title's depth marks: a draw of its world mesh keeps its facets, the surface its collision stands on.
  const present::DepthTest *world = nullptr;
};

// One triangle's cubic Bezier patch in view space, before a plane places it.
struct SmoothPatch {
  using Point = std::array<float, 3>;
  // Corners 0, 1, 2; edge 0-1's control points near 0 then near 1, edge 1-2's, edge 2-0's; then the centre.
  std::array<Point, 10> points{};
  std::array<float, 3> nearer{}; // each corner's RecordVertex::nearer
  // The projection every corner shares: target x = centreX + focal * view x / view z, VRAM-space native pixels.
  float focal = 0.0F;
  float centreX = 0.0F;
  float centreY = 0.0F;
  // Each edge's furthest bulge off its chord, native pixels; 0 for a straight (hard or flat) edge.
  std::array<float, 3> bulge{};
  // Each edge runs from its higher welded vertex to its lower: both faces evaluate it from the lower one.
  std::array<bool, 3> reversed{};
};

// The patches of one record, rebuilt per plan.
class RecordSmoothing {
public:
  // `entries`' polygon patches; none while `settings` is off.
  void build(std::span<const present::RecordEntry> entries, const RecordSmooth &settings);
  // Triangle `triangle` (a quad's second is 1) of entry `entry`'s patch, null when it draws flat.
  [[nodiscard]] const SmoothPatch *patch(std::size_t entry, int triangle) const {
    const std::size_t at = (entry * 2) + static_cast<std::size_t>(triangle);
    if (at >= patchOf_.size() || patchOf_[at] < 0) {
      return nullptr;
    }
    return &patches_[static_cast<std::size_t>(patchOf_[at])];
  }

private:
  struct Vertex {
    std::uint32_t model = 0;
    int x = 0;
    int y = 0;
    SmoothPatch::Point view{};
    float focal = 0.0F;
    float centreX = 0.0F;
    float centreY = 0.0F;
  };
  struct Face {
    std::uint32_t entry = 0;
    int triangle = 0;
    std::array<std::uint32_t, 3> corners{}; // welded vertices
    std::array<std::uint8_t, 3> vertices{}; // the primitive's vertex of each corner
    SmoothPatch::Point normal{};            // unit, towards the eye
    float area = 0.0F;
    std::array<SmoothPatch::Point, 3> cornerNormals{}; // cornerNormal of each corner
  };
  // One face's side of an edge: lo and hi its welded vertices, lo < hi.
  struct Side {
    std::uint64_t key = 0; // lo << 32 | hi
    std::uint32_t face = 0;
    int edge = 0; // the face's edge: corner `edge` to corner `edge + 1`
  };
  struct Edge {
    SmoothPatch::Point nearLo{};
    SmoothPatch::Point nearHi{};
    float bulge = 0.0F;
  };

  std::uint32_t weld(const present::RecordVertex &vertex);
  [[nodiscard]] SmoothPatch::Point cornerNormal(const Face &face, int corner) const;
  [[nodiscard]] Edge shapeEdge(std::span<const Side> sides) const;
  // The `smooth` channel's line of each draw site's mesh.
  void logSites() const;

  std::span<const present::RecordEntry> entries_;
  float creaseCos_ = 1.0F;
  const present::DepthTest *world_ = nullptr;
  std::vector<Vertex> vertices_;
  std::vector<std::uint32_t> slots_; // open-addressed weld table: vertex + 1, 0 empty
  std::vector<Face> faces_;
  std::vector<Side> sides_;
  std::vector<std::uint32_t> incidence_; // faces of each vertex, from incidenceStart_
  std::vector<std::uint32_t> incidenceStart_;
  std::vector<Edge> edges_; // per face edge (face * 3 + edge), lo to hi
  std::vector<SmoothPatch> patches_;
  std::vector<std::int32_t> patchOf_; // per entry triangle, -1 for none
};

} // namespace psx::gpu
