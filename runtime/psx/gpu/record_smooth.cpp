// record_smooth.cpp — a record's polygons welded into meshes and their curved patches (plan 0223). Curved PN
// triangles: Vlachos et al.; shared edge control points: NVIDIA's PN-AEN.
#include "record_smooth.h"

#include <lucent/log.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>
#include <string>

namespace psx::gpu {
namespace {

using Point = SmoothPatch::Point;

Point add(const Point &a, const Point &b) {
  return {a[0] + b[0], a[1] + b[1], a[2] + b[2]};
}
Point sub(const Point &a, const Point &b) {
  return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}
Point scaled(const Point &a, float k) {
  return {a[0] * k, a[1] * k, a[2] * k};
}
float dot(const Point &a, const Point &b) {
  return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]);
}
Point cross(const Point &a, const Point &b) {
  return {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])};
}
float length(const Point &a) {
  return std::sqrt(dot(a, a));
}

// The edge control point near `p` towards `q`: the edge's third projected onto p's tangent plane (normal `n`).
Point tangentThird(const Point &p, const Point &q, const Point &n) {
  return scaled(sub(add(scaled(p, 2.0F), q), scaled(n, dot(sub(q, p), n))), 1.0F / 3.0F);
}

// A patch point stays this far in front of the eye, as a share of its edge's nearer corner: a curve bending behind the
// eye has no place on screen.
constexpr float kNearestShare = 0.5F;
// A cubic's furthest point off its chord, as a share of its control points' furthest.
constexpr float kCubicReach = 0.75F;
// A vertex welds onto another of its word whose depth lies within this share of it.
constexpr float kWeldDepthShare = 0.02F;

constexpr lucent::Channel kSmoothChannel{"smooth"};

// Why a polygon is not welded, for the `smooth` channel's line.
enum class Refusal : std::uint8_t { None, Blended, Flat, NoSite, NoProjection, Placed, World, Count };

Refusal refusal(const present::DrawPrimitive &primitive, const present::DepthTest *world) {
  if (primitive.semiTransparent || primitive.state.maskCheck) {
    return Refusal::Blended;
  }
  if (primitive.ui || primitive.outlineFont) {
    return Refusal::Flat;
  }
  if (primitive.site == 0) {
    return Refusal::NoSite;
  }
  // The game's characters stand on its world mesh's flat polygons; a curve there would sink them into it.
  if (world != nullptr && world->drawsWorld(primitive.site)) {
    return Refusal::World;
  }
  for (int v = 0; v < primitive.vertexCount; v++) {
    const present::RecordVertex &vertex = primitive.vertices[static_cast<std::size_t>(v)];
    if (vertex.placed) {
      return Refusal::Placed;
    }
    if (vertex.focal <= 0.0F || vertex.depth + vertex.nearer <= 0.0F) {
      return Refusal::NoProjection;
    }
  }
  return Refusal::None;
}

std::uint64_t mix(std::uint64_t hash) {
  hash ^= hash >> 29u;
  return hash * 0xBF58476D1CE4E5B9ull;
}

} // namespace

std::uint32_t RecordSmoothing::weld(const present::RecordVertex &vertex) {
  const float z = vertex.depth + vertex.nearer;
  const float placeX = static_cast<float>(vertex.x) + vertex.subX;
  const float placeY = static_cast<float>(vertex.y) + vertex.subY;
  const Vertex made{
      .model = vertex.model,
      .x = vertex.x,
      .y = vertex.y,
      .view = {(placeX - vertex.centreX) / vertex.focal * z, (placeY - vertex.centreY) / vertex.focal * z, z},
      .focal = vertex.focal,
      .centreX = vertex.centreX,
      .centreY = vertex.centreY};
  const std::uint64_t hash = mix((static_cast<std::uint64_t>(made.model) * 0xC2B2AE3D27D4EB4Full) ^
                                 (static_cast<std::uint64_t>(static_cast<std::uint32_t>(made.x)) << 32u) ^
                                 (static_cast<std::uint64_t>(static_cast<std::uint32_t>(made.y)) * 0x165667B1u));
  const std::size_t mask = slots_.size() - 1;
  for (std::size_t at = static_cast<std::size_t>(hash >> 32u) & mask;; at = (at + 1) & mask) {
    std::uint32_t &slot = slots_[at];
    if (slot == 0) {
      vertices_.push_back(made);
      slot = static_cast<std::uint32_t>(vertices_.size());
      return slot - 1;
    }
    const Vertex &held = vertices_[slot - 1];
    if (held.model == made.model && held.x == made.x && held.y == made.y && held.focal == made.focal &&
        held.centreX == made.centreX && held.centreY == made.centreY &&
        std::abs(held.view[2] - z) <= kWeldDepthShare * std::max(held.view[2], z)) {
      return slot - 1;
    }
  }
}

Point RecordSmoothing::cornerNormal(const Face &face, int corner) const {
  const std::uint32_t vertex = face.corners.at(static_cast<std::size_t>(corner));
  Point sum{};
  for (std::uint32_t i = incidenceStart_[vertex]; i < incidenceStart_[vertex + 1]; i++) {
    const Face &other = faces_[incidence_[i]];
    if (dot(face.normal, other.normal) >= creaseCos_) {
      sum = add(sum, scaled(other.normal, other.area));
    }
  }
  const float l = length(sum);
  return l > 0.0F ? scaled(sum, 1.0F / l) : face.normal;
}

RecordSmoothing::Edge RecordSmoothing::shapeEdge(std::span<const Side> sides) const {
  const auto lo = static_cast<std::uint32_t>(sides.front().key >> 32u);
  const auto hi = static_cast<std::uint32_t>(sides.front().key);
  const Vertex &from = vertices_[lo];
  const Point &p = from.view;
  const Point &q = vertices_[hi].view;
  const Edge straight{.nearLo = scaled(add(scaled(p, 2.0F), q), 1.0F / 3.0F),
                      .nearHi = scaled(add(scaled(q, 2.0F), p), 1.0F / 3.0F)};
  if (sides.size() > 2) {
    return straight;
  }
  if (sides.size() == 2) {
    const Face &a = faces_[sides[0].face];
    const Face &b = faces_[sides[1].face];
    if (dot(a.normal, b.normal) < creaseCos_) {
      return straight;
    }
  }
  // PN-AEN: each end's control point is the mean of its faces' tangent thirds.
  Edge edge;
  for (const Side &side : sides) {
    const Face &face = faces_[side.face];
    const int loCorner = face.corners[static_cast<std::size_t>(side.edge)] == lo ? side.edge : (side.edge + 1) % 3;
    const int hiCorner = loCorner == side.edge ? (side.edge + 1) % 3 : side.edge;
    edge.nearLo = add(edge.nearLo, tangentThird(p, q, face.cornerNormals.at(static_cast<std::size_t>(loCorner))));
    edge.nearHi = add(edge.nearHi, tangentThird(q, p, face.cornerNormals.at(static_cast<std::size_t>(hiCorner))));
  }
  const float share = 1.0F / static_cast<float>(sides.size());
  edge.nearLo = scaled(edge.nearLo, share);
  edge.nearHi = scaled(edge.nearHi, share);
  const float nearest = kNearestShare * std::min(p[2], q[2]);
  if (edge.nearLo[2] < nearest || edge.nearHi[2] < nearest) {
    return straight;
  }
  // The bulge on screen: each control point's distance off the projected chord.
  const auto onScreen = [&](const Point &point) {
    return std::array<float, 2>{from.centreX + (from.focal * point[0] / point[2]),
                                from.centreY + (from.focal * point[1] / point[2])};
  };
  const std::array<float, 2> a = onScreen(p);
  const std::array<float, 2> b = onScreen(q);
  const float dx = b[0] - a[0];
  const float dy = b[1] - a[1];
  const float chord = std::sqrt((dx * dx) + (dy * dy));
  // Signed: positive on the side away from the chord's left.
  const auto side = [&](const Point &point) {
    const std::array<float, 2> c = onScreen(point);
    return ((c[0] - a[0]) * dy) - ((c[1] - a[1]) * dx);
  };
  if (!(chord > 0.0F)) {
    return straight;
  }
  // An edge no other welded face shares may meet a face drawn apart (another model, a T-junction): it curves only out
  // of its face on screen, so the patch still covers its flat triangle there and nothing behind shows through. A
  // control point inside goes back onto the chord, so an edge turning past it curves by degrees, never at once.
  if (sides.size() == 1) {
    const Face &face = faces_[sides[0].face];
    const std::uint32_t opposite = face.corners[static_cast<std::size_t>((sides[0].edge + 2) % 3)];
    const float inside = side(vertices_[opposite].view);
    for (Point *point : {&edge.nearLo, &edge.nearHi}) {
      const float off = side(*point);
      if (off * inside > 0.0F) {
        const float back = off * (*point)[2] / (from.focal * chord * chord);
        (*point)[0] -= back * dy;
        (*point)[1] += back * dx;
      }
    }
  }
  edge.bulge = kCubicReach * std::max(std::abs(side(edge.nearLo)), std::abs(side(edge.nearHi))) / chord;
  return edge;
}

void RecordSmoothing::logSites() const {
  // Per draw site: faces, edges one face holds, edges two share, straight edges among both, patches.
  struct Site {
    std::uint32_t site = 0;
    std::array<std::size_t, 5> counts{};
  };
  std::vector<Site> sites;
  const auto of = [&](std::uint32_t face) -> std::array<std::size_t, 5> & {
    const std::uint32_t site = std::get<present::DrawPrimitive>(entries_[faces_[face].entry]).site;
    auto found = std::ranges::find(sites, site, &Site::site);
    if (found == sites.end()) {
      sites.push_back({.site = site});
      found = sites.end() - 1;
    }
    return found->counts;
  };
  for (std::size_t f = 0; f < faces_.size(); f++) {
    of(static_cast<std::uint32_t>(f))[0]++;
  }
  for (std::size_t first = 0; first < sides_.size();) {
    std::size_t end = first + 1;
    while (end < sides_.size() && sides_[end].key == sides_[first].key) {
      end++;
    }
    std::array<std::size_t, 5> &counts = of(sides_[first].face);
    counts[end - first == 1 ? 1 : 2]++;
    const Side &side = sides_[first];
    counts[3] +=
        edges_[(static_cast<std::size_t>(side.face) * 3) + static_cast<std::size_t>(side.edge)].bulge > 0.0F ? 0 : 1;
    first = end;
  }
  std::string line;
  for (const Site &site : sites) {
    line +=
        std::format(" {:08X}:{}/{}/{}/{}", site.site, site.counts[0], site.counts[1], site.counts[2], site.counts[3]);
  }
  lucent::debug("smooth", "sites (faces/open edges/shared edges/straight edges):{}", line);
}

void RecordSmoothing::build(std::span<const present::RecordEntry> entries, const RecordSmooth &settings) {
  patches_.clear();
  patchOf_.clear();
  if (!settings.on) {
    return;
  }
  entries_ = entries;
  creaseCos_ = settings.creaseCos;
  world_ = settings.world;
  patchOf_.assign(entries.size() * 2, -1);
  std::array<std::size_t, static_cast<std::size_t>(Refusal::Count)> refused{};
  for (const present::RecordEntry &entry : entries) {
    const auto *primitive = std::get_if<present::DrawPrimitive>(&entry);
    if (primitive != nullptr && primitive->kind == present::PrimitiveKind::Polygon) {
      refused.at(static_cast<std::size_t>(refusal(*primitive, world_)))++;
    }
  }
  const std::size_t candidates = refused[0];
  if (candidates == 0) {
    return;
  }
  vertices_.clear();
  faces_.clear();
  slots_.assign(std::bit_ceil(std::max<std::size_t>(16, candidates * 8)), 0u);
  for (std::size_t e = 0; e < entries.size(); e++) {
    const auto *primitive = std::get_if<present::DrawPrimitive>(&entries[e]);
    if (primitive == nullptr || primitive->kind != present::PrimitiveKind::Polygon ||
        refusal(*primitive, world_) != Refusal::None) {
      continue;
    }
    std::array<std::uint32_t, 4> welded{};
    for (int v = 0; v < primitive->vertexCount; v++) {
      welded.at(static_cast<std::size_t>(v)) = weld(primitive->vertices.at(static_cast<std::size_t>(v)));
    }
    for (int t = 0; t + 2 < primitive->vertexCount; t++) {
      Face face{.entry = static_cast<std::uint32_t>(e), .triangle = t};
      for (std::size_t k = 0; k < 3; k++) {
        face.vertices.at(k) = static_cast<std::uint8_t>(static_cast<std::size_t>(t) + k);
        face.corners.at(k) = welded.at(face.vertices.at(k));
      }
      const Vertex &a = vertices_[face.corners[0]];
      const Vertex &b = vertices_[face.corners[1]];
      const Vertex &c = vertices_[face.corners[2]];
      if (face.corners[0] == face.corners[1] || face.corners[1] == face.corners[2] ||
          face.corners[0] == face.corners[2] || a.focal != b.focal || a.focal != c.focal || a.centreX != b.centreX ||
          a.centreX != c.centreX || a.centreY != b.centreY || a.centreY != c.centreY) {
        continue;
      }
      Point normal = cross(sub(b.view, a.view), sub(c.view, a.view));
      const float area = length(normal);
      if (!(area > 0.0F)) {
        continue;
      }
      // Towards the eye at the view origin.
      normal = scaled(normal, (dot(normal, a.view) > 0.0F ? -1.0F : 1.0F) / area);
      face.normal = normal;
      face.area = area;
      faces_.push_back(face);
    }
  }
  // Each vertex's faces.
  incidenceStart_.assign(vertices_.size() + 1, 0u);
  for (const Face &face : faces_) {
    for (const std::uint32_t corner : face.corners) {
      incidenceStart_[corner + 1]++;
    }
  }
  for (std::size_t v = 0; v < vertices_.size(); v++) {
    incidenceStart_[v + 1] += incidenceStart_[v];
  }
  incidence_.resize(incidenceStart_.back());
  {
    std::vector<std::uint32_t> &next = slots_; // the weld table is done with
    next.assign(incidenceStart_.begin(), incidenceStart_.end() - 1);
    for (std::size_t f = 0; f < faces_.size(); f++) {
      for (const std::uint32_t corner : faces_[f].corners) {
        incidence_[next[corner]++] = static_cast<std::uint32_t>(f);
      }
    }
  }
  for (Face &face : faces_) {
    for (int k = 0; k < 3; k++) {
      face.cornerNormals.at(static_cast<std::size_t>(k)) = cornerNormal(face, k);
    }
  }
  // Each edge's sides, together.
  sides_.clear();
  for (std::size_t f = 0; f < faces_.size(); f++) {
    for (int k = 0; k < 3; k++) {
      const std::uint32_t a = faces_[f].corners.at(static_cast<std::size_t>(k));
      const std::uint32_t b = faces_[f].corners.at(static_cast<std::size_t>((k + 1) % 3));
      sides_.push_back(Side{.key = (static_cast<std::uint64_t>(std::min(a, b)) << 32u) | std::max(a, b),
                            .face = static_cast<std::uint32_t>(f),
                            .edge = k});
    }
  }
  std::ranges::sort(sides_, [](const Side &a, const Side &b) {
    return a.key != b.key ? a.key < b.key : a.face < b.face;
  });
  edges_.assign(faces_.size() * 3, Edge{});
  std::size_t curvedEdges = 0;
  std::size_t edgeCount = 0;
  for (std::size_t first = 0; first < sides_.size();) {
    std::size_t end = first + 1;
    while (end < sides_.size() && sides_[end].key == sides_[first].key) {
      end++;
    }
    const std::span<const Side> group(sides_.data() + first, end - first);
    const Edge edge = shapeEdge(group);
    edgeCount++;
    curvedEdges += edge.bulge > 0.0F ? 1 : 0;
    for (const Side &side : group) {
      edges_[(static_cast<std::size_t>(side.face) * 3) + static_cast<std::size_t>(side.edge)] = edge;
    }
    first = end;
  }
  // Each face with a curved edge as its patch.
  for (std::size_t f = 0; f < faces_.size(); f++) {
    const Face &face = faces_[f];
    SmoothPatch patch;
    bool curved = false;
    const auto &primitive = std::get<present::DrawPrimitive>(entries_[face.entry]);
    for (std::size_t k = 0; k < 3; k++) {
      patch.points.at(k) = vertices_[face.corners.at(k)].view;
      patch.nearer.at(k) = primitive.vertices.at(face.vertices.at(k)).nearer;
      const std::uint32_t start = face.corners.at(k);
      const std::uint32_t end = face.corners.at((k + 1) % 3);
      const Edge &edge = edges_[(f * 3) + k];
      patch.reversed.at(k) = start > end;
      patch.points.at(3 + (2 * k)) = start < end ? edge.nearLo : edge.nearHi;
      patch.points.at(4 + (2 * k)) = start < end ? edge.nearHi : edge.nearLo;
      patch.bulge.at(k) = edge.bulge;
      curved = curved || edge.bulge > 0.0F;
    }
    if (!curved) {
      continue;
    }
    Point edgeMean{};
    for (std::size_t i = 3; i < 9; i++) {
      edgeMean = add(edgeMean, patch.points.at(i));
    }
    edgeMean = scaled(edgeMean, 1.0F / 6.0F);
    const Point cornerMean = scaled(add(add(patch.points[0], patch.points[1]), patch.points[2]), 1.0F / 3.0F);
    const Point centre = add(edgeMean, scaled(sub(edgeMean, cornerMean), 0.5F));
    const float nearest = kNearestShare * std::min({patch.points[0][2], patch.points[1][2], patch.points[2][2]});
    patch.points[9] = centre[2] >= nearest ? centre : edgeMean;
    const Vertex &corner = vertices_[face.corners[0]];
    patch.focal = corner.focal;
    patch.centreX = corner.centreX;
    patch.centreY = corner.centreY;
    patchOf_[(static_cast<std::size_t>(face.entry) * 2) + static_cast<std::size_t>(face.triangle)] =
        static_cast<std::int32_t>(patches_.size());
    patches_.push_back(patch);
  }
  if (kSmoothChannel.enabled()) {
    logSites();
  }
  lucent::debug(
      "smooth",
      "polygons welded {} (refused: blended {}, flat {}, no site {}, no projection {}, placed {}, world {}); {} "
      "vertices, "
      "{} faces, {} edges ({} curved), {} patches",
      candidates,
      refused[1],
      refused[2],
      refused[3],
      refused[4],
      refused[5],
      refused[6],
      vertices_.size(),
      faces_.size(),
      edgeCount,
      curvedEdges,
      patches_.size());
}

} // namespace psx::gpu
