// depth_test.h — which record primitives test and write depth: the opaque polygons of the draw functions a title marks,
// every vertex with a known depth. Everything else draws in OT slot order.
#pragma once

#include "frame_record.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

namespace psx::present {

// How a marked draw's polygons order among themselves.
enum class DepthOrder : std::uint8_t {
  // Each polygon tests and writes depth (a terrain mesh sorted per polygon). A later polygon loses only where it lies
  // farther than an earlier one by more than that one's `bin`: the guest's sort cannot order surfaces closer than that.
  Polygon,
  // A model the guest sorts into one OT slot, its parts painter-ordered: it draws over everything the slot order put
  // before it, as retail does, and writes its depth so what the slot order puts after it is tested against it. Over
  // ground cover it is tested, at its true depth: the console had no cover to sort it against.
  Object,
  // A model whose parts the guest paints in its own order, named by its vertices' GtePlace::model: each part tests
  // against everything drawn before it but the model's own parts, which it paints over in order, and leaves the
  // nearest of its depth moved back by its `back` and the depth already there.
  Model,
  // A polygon that draws only where nothing that wrote depth before it lies nearer, and writes none: a translucent
  // surface a title marks (water passing behind a cliff), or a glow (a FlameShade's polygon), which the planner also
  // draws after the later depth writers over it, so a wall the slot order puts after it hides it only where the wall
  // is nearer.
  Tested,
  // A solid model's polygons, each at its exact depth: every pixel tests and writes, in one draw however its polygons
  // overlap. For models whose surfaces never fight, as host-built ones; `bin` moves the written depth and the test
  // alike.
  Solid,
};

// How a marked draw's polygons test: their order, the view units their written depth lies back by, for a Model the
// model they belong to, and whether a shadow scene shades them.
struct DepthMark {
  DepthOrder order = DepthOrder::Polygon;
  float bin = 0.0f;
  std::uint32_t model = 0;
  bool shadowed = true;
  bool glass = false; // its translucent polygons draw as Tested
};

class DepthTest {
public:
  // The opaque world polygons whose every vertex `function` placed: its guest SWC2s of its own projections, or the
  // stores of the native override at that entry. A guest copy of a placed word (SW, or MTC2/LWC2 then SWC2) keeps
  // the site that placed it. World geometry, or a 2D fill placed at a world plane's depth (a portal opening); never
  // HUD, sky, decal or shadow draws, and a translucent one only as Tested. `bin` is the depth (title view units) one
  // slot of the guest's sort spans for a Polygon draw. `shadowed` false: no surface of this place, so no shadow falls
  // on it (a view through a portal).
  void mark(std::uint32_t function, DepthOrder order, float bin = 0.0f, bool shadowed = true) {
    if (!find(function)) {
      marks_.push_back({function, {.order = order, .bin = bin, .shadowed = shadowed}});
    }
  }
  // The translucent polygons of the marked `function` (a pane, a visor) only read depth, as a Tested draw's do, and so
  // take the straight textures its opaque ones have.
  void testsGlass(std::uint32_t function) {
    for (Mark &mark : marks_) {
      if (mark.function == function) {
        mark.mark.glass = true;
      }
    }
  }
  // From view depth `from` on, the polygons of the Polygon draws thin out in a dither pattern and are gone at `to`,
  // where the title stops drawing them, so none appears or vanishes at once; from == to turns it off. A polygon that is
  // thinning only reads depth.
  void fadeOut(float from, float to) {
    fadeFrom_ = from;
    fadeTo_ = to;
  }
  // `function`'s polygons, which test no depth, fade as the Polygon draws do.
  void fades(std::uint32_t function) {
    fading_.push_back(function);
  }
  // The polygons of `model` (GtePlace::model) show by `share`, 0 to 1, in the same dither at any distance: a character
  // the camera stands in. Until `showModels`.
  void fadeModel(std::uint32_t model, float share) {
    models_.push_back({.model = model, .share = share});
  }
  void showModels() {
    models_.clear();
  }
  // How much of `primitive` shows, 0 to 1.
  [[nodiscard]] float shown(const DrawPrimitive &primitive) const {
    if (const std::uint32_t model = primitive.vertices[0].model;
        model != 0 && primitive.kind == PrimitiveKind::Polygon) {
      if (const auto faded = std::ranges::find(models_, model, &ModelShare::model); faded != models_.end()) {
        return faded->share;
      }
    }
    if (fadeTo_ <= fadeFrom_ || primitive.kind != PrimitiveKind::Polygon || primitive.site == 0 ||
        (!drawsWorld(primitive.site) && std::ranges::find(fading_, primitive.site) == fading_.end())) {
      return 1.0f;
    }
    float sum = 0.0f;
    for (int v = 0; v < primitive.vertexCount; v++) {
      const float depth = primitive.vertices[static_cast<std::size_t>(v)].depth;
      if (depth <= 0.0f) {
        return 1.0f;
      }
      sum += depth;
    }
    const float mean = sum / static_cast<float>(primitive.vertexCount);
    return std::clamp((fadeTo_ - mean) / (fadeTo_ - fadeFrom_), 0.0f, 1.0f);
  }
  [[nodiscard]] bool marksAny() const {
    return !marks_.empty();
  }
  // Whether `function` draws the title's world mesh (a Polygon mark): the surface its collision is built on.
  [[nodiscard]] bool drawsWorld(std::uint32_t function) const {
    const std::optional<DepthMark> marked = find(function);
    return marked && marked->order == DepthOrder::Polygon;
  }
  // Whether `primitive` is a marked draw's that only reads depth (a Tested mark, translucent or not, or glass).
  [[nodiscard]] bool readsOnly(const DrawPrimitive &primitive) const {
    if (primitive.kind != PrimitiveKind::Polygon) {
      return false;
    }
    const std::optional<DepthMark> marked = find(primitive.site);
    return marked &&
           (marked->order == DepthOrder::Tested || (marked->glass && primitive.semiTransparent) ||
            shown(primitive) < 1.0f) &&
           std::all_of(primitive.vertices.begin(),
                       primitive.vertices.begin() + primitive.vertexCount,
                       [](const RecordVertex &vertex) {
                         return vertex.depth > 0.0f;
                       });
  }
  // How `primitive` tests and writes depth, or nothing when it draws in slot order or only reads.
  [[nodiscard]] std::optional<DepthMark> tests(const DrawPrimitive &primitive) const {
    if (primitive.kind != PrimitiveKind::Polygon || primitive.semiTransparent) {
      return std::nullopt;
    }
    const std::optional<DepthMark> marked = find(primitive.site);
    if (!marked || marked->order == DepthOrder::Tested) {
      return std::nullopt;
    }
    const std::uint32_t model = primitive.vertices[0].model;
    for (int v = 0; v < primitive.vertexCount; v++) {
      const RecordVertex &vertex = primitive.vertices[static_cast<std::size_t>(v)];
      if (vertex.depth <= 0.0f) {
        return std::nullopt;
      }
      // A Model part's vertices name one model, or it draws in slot order.
      if (marked->order == DepthOrder::Model && (model == 0 || vertex.model != model)) {
        return std::nullopt;
      }
    }
    if (shown(primitive) < 1.0f) {
      return std::nullopt;
    }
    DepthMark how = *marked;
    how.model = model;
    return how;
  }

private:
  struct Mark {
    std::uint32_t function = 0;
    DepthMark mark;
  };
  struct ModelShare {
    std::uint32_t model = 0;
    float share = 1.0f;
  };
  [[nodiscard]] std::optional<DepthMark> find(std::uint32_t function) const {
    if (function == 0) {
      return std::nullopt;
    }
    const auto found = std::ranges::find(marks_, function, &Mark::function);
    return found != marks_.end() ? std::optional(found->mark) : std::nullopt;
  }

  std::vector<Mark> marks_;
  std::vector<std::uint32_t> fading_;
  std::vector<ModelShare> models_;
  float fadeFrom_ = 0.0f;
  float fadeTo_ = 0.0f;
};

} // namespace psx::present
