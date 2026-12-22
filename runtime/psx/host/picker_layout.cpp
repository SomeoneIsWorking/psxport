#include "picker_layout.h"

#include <algorithm>
#include <cmath>

namespace psx::host {
namespace {

// Below this a panel's share has arrived. Compared with == the animation would either never settle
// (0.1 * 0.75 forever) or settle instantly.
constexpr float kSettled = 0.0005f;

// The least of the width an unselected panel keeps when the selected one widens to its picture.
constexpr float kNarrowestShare = 0.2f;

} // namespace

PickerLayout::PickerLayout(int panelCount, Motion motion)
    : mPanelCount(std::max(panelCount, 0)), mConfiguredShare(std::clamp(motion.selectedShare, 0.0f, 1.0f)),
      mSelectedShare(mConfiguredShare), mSlantPerWidth(motion.slantPerWidth),
      mResponse(std::clamp(motion.responsePerFrame, 0.01f, 1.0f)) {
  retarget(0);
  mShare = mTargetShare; // a layout starts settled; the first advance() has nothing to animate
}

void PickerLayout::setSelection(int selected) {
  retarget(selected);
}

void PickerLayout::snap(int selected) {
  retarget(selected);
  mShare = mTargetShare;
}

void PickerLayout::pick(int selected) {
  if (mPanelCount <= 0) {
    return;
  }
  mPicked = true;
  mTargetShare.assign(static_cast<std::size_t>(mPanelCount), 0.0f);
  mTargetShare[static_cast<std::size_t>(std::clamp(selected, 0, mPanelCount - 1))] = 1.0f;
  mTargetSlantScale = 0.0f;
}

void PickerLayout::retarget(int selected) {
  if (mPanelCount <= 0) {
    mTargetShare.clear();
    return;
  }
  mSelected = std::clamp(selected, 0, mPanelCount - 1);
  if (mPanelCount == 1) {
    mTargetShare.assign(1, 1.0f);
    return;
  }
  // The shares sum to one: the selected panel's, and the rest split evenly.
  mTargetShare.assign(static_cast<std::size_t>(mPanelCount),
                      (1.0f - mSelectedShare) / static_cast<float>(mPanelCount - 1));
  mTargetShare[static_cast<std::size_t>(mSelected)] = mSelectedShare;
}

void PickerLayout::setSurface(int width, int height) {
  mSurfaceW = std::max(width, 0);
  mSurfaceH = std::max(height, 0);
}

void PickerLayout::widenSelectedTo(int pictureWidth) {
  if (mPicked || mPanelCount <= 1 || mSurfaceW <= 0) {
    return;
  }
  const float widest = std::max(1.0f - (kNarrowestShare * static_cast<float>(mPanelCount - 1)), mConfiguredShare);
  const int overhang =
      selectedCoverWidth() - static_cast<int>(std::lround(mSelectedShare * static_cast<float>(mSurfaceW)));
  const float wanted = static_cast<float>(pictureWidth - overhang) / static_cast<float>(mSurfaceW);
  const float share = std::clamp(wanted, mConfiguredShare, widest);
  if (share != mSelectedShare) {
    mSelectedShare = share;
    snap(mSelected);
  }
}

bool PickerLayout::advance() {
  if (mPanelCount <= 0) {
    return false;
  }
  bool settling = false;
  if (std::fabs(mTargetSlantScale - mSlantScale) <= kSettled) {
    mSlantScale = mTargetSlantScale;
  } else {
    mSlantScale += (mTargetSlantScale - mSlantScale) * mResponse;
    settling = true;
  }
  for (int i = 0; i < mPanelCount; ++i) {
    const std::size_t index = static_cast<std::size_t>(i);
    const float remaining = mTargetShare[index] - mShare[index];
    if (std::fabs(remaining) <= kSettled) {
      mShare[index] = mTargetShare[index];
      continue;
    }
    // A fixed fraction of what is left, so a long travel does not snap and a short one crawl.
    mShare[index] += remaining * mResponse;
    settling = true;
  }
  return settling;
}

PanelLayout PickerLayout::panel(int index) const {
  return layoutAt(index, mShare, mSlantScale);
}

int PickerLayout::selectedClearWidth() const {
  if (mPanelCount <= 1) {
    return mSurfaceW;
  }
  return std::max(static_cast<int>(std::lround(mSelectedShare * static_cast<float>(mSurfaceW))) - slantPixels(), 0);
}

int PickerLayout::selectedCoverWidth() const {
  if (mPanelCount <= 1) {
    return mSurfaceW;
  }
  // Half a slant hangs over each leaning seam, and of two panels each has only one.
  const int overhang = mPanelCount == 2 ? (slantPixels() + 1) / 2 : slantPixels();
  return static_cast<int>(std::lround(mSelectedShare * static_cast<float>(mSurfaceW))) + overhang;
}

int PickerLayout::slantPixels() const {
  return static_cast<int>(std::lround(mSlantPerWidth * static_cast<float>(mSurfaceW)));
}

PanelLayout PickerLayout::layoutAt(int index, const std::vector<float> &shares, float slantScale) const {
  PanelLayout out;
  if (mPanelCount <= 0 || index < 0 || index >= mPanelCount || mSurfaceW <= 0 || mSurfaceH <= 0) {
    return out;
  }
  // Each panel starts where the one before it ended, so a panel's right edge IS its neighbour's
  // left edge by construction.
  float edge = 0.0f;
  for (int i = 0; i < index; ++i) {
    edge += shares[static_cast<std::size_t>(i)];
  }
  const float start = edge;
  const float width = shares[static_cast<std::size_t>(index)];
  const int x = static_cast<int>(std::lround(start * static_cast<float>(mSurfaceW)));
  // The last panel ends on the surface edge whatever rounding the shares carry.
  const int right = index == mPanelCount - 1
                        ? mSurfaceW
                        : static_cast<int>(std::lround((start + width) * static_cast<float>(mSurfaceW)));
  out.bounds = psx::present::PaneRect{x, 0, std::max(right - x, 0), mSurfaceH};
  // A fraction of the width, not the height: the slant is a horizontal displacement, and a
  // fraction of the height makes it invisible on a wide window.
  out.slantX = static_cast<int>(std::lround(mSlantPerWidth * slantScale * static_cast<float>(mSurfaceW)));
  // At the tiling edge the seam is half a slant left at the top and half a slant right at the
  // bottom. The row's two outer edges are the window's own and stand vertical, or each panel's
  // corner falls outside the surface it is meant to fill.
  const int half = (out.slantX + 1) / 2;
  const bool first = index == 0;
  const bool last = index + 1 == mPanelCount;
  out.seams.leftTopX = first ? 0 : x - half;
  out.seams.rightTopX = last ? mSurfaceW : right - half;
  out.seams.leftBottomX = first ? 0 : x - half + out.slantX;
  out.seams.rightBottomX = last ? mSurfaceW : right - half + out.slantX;
  // The upright rectangle the pane is drawn in must enclose every point the two seams pass
  // through; neighbours overlap across their shared seam by up to one slant, and the mask makes
  // each pixel belong to exactly one of them.
  const int coverLeft = std::min(out.seams.leftTopX, out.seams.leftBottomX);
  const int coverRight = std::max(out.seams.rightTopX, out.seams.rightBottomX);
  out.cover = psx::present::PaneRect{coverLeft, 0, std::max(coverRight - coverLeft, 0), mSurfaceH};
  return out;
}

} // namespace psx::host
