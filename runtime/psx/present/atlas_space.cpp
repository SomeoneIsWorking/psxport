#include "atlas_space.h"

#include <algorithm>
#include <utility>

namespace psx::present {
namespace {

constexpr int kFirstSide = 1024;

int widthOf(const gpu::RecordRect &rect) {
  return rect.x1 - rect.x0;
}
int heightOf(const gpu::RecordRect &rect) {
  return rect.y1 - rect.y0;
}

} // namespace

// The smallest free leaf that holds width x height.
AtlasSpace::Node *AtlasSpace::fit(Node &node, int width, int height) {
  if (node.taken || widthOf(node.rect) < width || heightOf(node.rect) < height) {
    return nullptr;
  }
  if (!node.first) {
    return &node;
  }
  Node *a = fit(*node.first, width, height);
  Node *b = fit(*node.second, width, height);
  if (a == nullptr || b == nullptr) {
    return a != nullptr ? a : b;
  }
  const auto area = [](const Node *leaf) {
    return static_cast<std::int64_t>(widthOf(leaf->rect)) * heightOf(leaf->rect);
  };
  return area(b) < area(a) ? b : a;
}

bool AtlasSpace::grow() {
  if (!root_) {
    size_ = {std::min(kFirstSide, most_.width), std::min(kFirstSide, most_.height)};
    root_ = std::make_unique<Node>();
    root_->rect = {0, 0, size_.width, size_.height};
    return true;
  }
  const bool wider = size_.width < most_.width && (size_.width <= size_.height || size_.height >= most_.height);
  if (!wider && size_.height >= most_.height) {
    return false;
  }
  const Size old = size_;
  if (wider) {
    size_.width = std::min(size_.width * 2, most_.width);
  } else {
    size_.height = std::min(size_.height * 2, most_.height);
  }
  auto root = std::make_unique<Node>();
  root->rect = {0, 0, size_.width, size_.height};
  root->second = std::make_unique<Node>();
  root->second->rect = {wider ? old.width : 0, wider ? 0 : old.height, size_.width, size_.height};
  root->first = std::move(root_);
  root_ = std::move(root);
  return true;
}

std::optional<gpu::RecordRect> AtlasSpace::take(int width, int height, bool mayGrow) {
  if (width <= 0 || height <= 0 || width > most_.width || height > most_.height) {
    return std::nullopt;
  }
  Node *leaf = root_ ? fit(*root_, width, height) : nullptr;
  while (leaf == nullptr) {
    if (!mayGrow || !grow()) {
      return std::nullopt;
    }
    leaf = fit(*root_, width, height);
  }
  // Cut the longer leftover first, until the leaf is the rectangle itself.
  while (widthOf(leaf->rect) != width || heightOf(leaf->rect) != height) {
    const gpu::RecordRect whole = leaf->rect;
    leaf->first = std::make_unique<Node>();
    leaf->second = std::make_unique<Node>();
    if (widthOf(whole) - width >= heightOf(whole) - height) {
      leaf->first->rect = {whole.x0, whole.y0, whole.x0 + width, whole.y1};
      leaf->second->rect = {whole.x0 + width, whole.y0, whole.x1, whole.y1};
    } else {
      leaf->first->rect = {whole.x0, whole.y0, whole.x1, whole.y0 + height};
      leaf->second->rect = {whole.x0, whole.y0 + height, whole.x1, whole.y1};
    }
    leaf = leaf->first.get();
  }
  leaf->taken = true;
  return leaf->rect;
}

bool AtlasSpace::release(Node &node, const gpu::RecordRect &taken) {
  if (!gpu::rectsOverlap(node.rect, taken)) {
    return false;
  }
  if (!node.first) {
    const bool found = node.taken && node.rect == taken;
    node.taken = node.taken && !found;
    return found;
  }
  if (!release(*node.first, taken) && !release(*node.second, taken)) {
    return false;
  }
  const auto isFree = [](const Node &half) {
    return !half.taken && !half.first;
  };
  if (isFree(*node.first) && isFree(*node.second)) {
    node.first.reset();
    node.second.reset();
  }
  return true;
}

void AtlasSpace::give(const gpu::RecordRect &taken) {
  if (root_) {
    release(*root_, taken);
  }
}

void AtlasSpace::clear() {
  root_.reset();
  size_ = {};
}

} // namespace psx::present
