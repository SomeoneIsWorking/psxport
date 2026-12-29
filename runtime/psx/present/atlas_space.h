// atlas_space.h — AtlasSpace: which parts of one growing texture are taken (plan 0319).
#pragma once

#include "record_geometry.h"

#include <cstdint>
#include <memory>
#include <optional>

namespace psx::present {

// Rectangles handed out and given back. Free space is a tree of halves, so a rectangle given back joins its neighbours.
class AtlasSpace {
public:
  struct Size {
    int width = 0;
    int height = 0;
    bool operator==(const Size &) const = default;
  };
  explicit AtlasSpace(Size most) : most_(most) {}

  // A free width x height rectangle, the texture grown up to its largest size when `mayGrow`; none when it does not
  // fit.
  std::optional<gpu::RecordRect> take(int width, int height, bool mayGrow);
  // Gives back a rectangle take() handed out.
  void give(const gpu::RecordRect &taken);
  void clear();
  [[nodiscard]] Size size() const {
    return size_;
  }
  [[nodiscard]] Size most() const {
    return most_;
  }

private:
  struct Node {
    gpu::RecordRect rect;
    bool taken = false;
    std::unique_ptr<Node> first;
    std::unique_ptr<Node> second;
  };
  static Node *fit(Node &node, int width, int height);
  static bool release(Node &node, const gpu::RecordRect &taken);
  bool grow();

  Size most_;
  Size size_;
  std::unique_ptr<Node> root_;
};

} // namespace psx::present
