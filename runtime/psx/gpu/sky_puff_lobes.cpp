// sky_puff_lobes.cpp — SkyPuffLobes. See sky_puff_lobes.h.
#include "sky_puff_lobes.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

namespace psx::gpu {
namespace {

using Lobe = std::array<float, 4>;

// A seed's value for `salt`, 0..1.
float seedHash(float seed, float salt) {
  const float turned = std::sin((seed * 12.9898F) + (salt * 78.233F)) * 43758.5453F;
  return turned - std::floor(turned);
}

float mix(float from, float to, float share) {
  return from + ((to - from) * share);
}

// A cumulus: its width over its height and its seed.
struct Cumulus {
  float width = 0.0F;
  float seed = 0.0F;
  int lobes = 0;
  float lift = 1.0F; // how much of its height its crown takes
};

// The billowing top over `x`: two seeded towers, each its own place, height and spread, over a seeded shoulder.
float cumulusTop(const Cumulus &puff, float x) {
  const auto hash = [&puff](float salt) {
    return seedHash(puff.seed, salt);
  };
  const auto tower = [x](float middle, float spread) {
    const float off = (x - middle) / spread;
    return std::exp(-off * off);
  };
  const float first = (hash(91.0F) - 0.5F) * 0.6F * puff.width;
  const float second = first + ((hash(92.0F) > 0.5F ? 1.0F : -1.0F) * (0.2F + (0.25F * hash(93.0F))) * puff.width);
  const float spread = (0.18F + (0.2F * hash(94.0F))) * puff.width;
  const float towers = std::max((0.75F + (0.25F * hash(95.0F))) * tower(first, spread),
                                (0.4F + (0.4F * hash(96.0F))) * tower(second, 0.8F * spread));
  const float shoulder = (0.3F + (0.15F * hash(97.0F))) * (1.0F - std::pow(std::abs(2.0F * x / puff.width), 4.0F));
  return std::max(towers, shoulder);
}

// A base row of lobes the flat base cuts, under a crown of lobes of many sizes beneath the top.
Lobe cumulusLobe(const Cumulus &puff, int j) {
  const float salt = static_cast<float>(j) * 4.0F;
  const float h0 = seedHash(puff.seed, salt + 1.0F);
  const float h1 = seedHash(puff.seed, salt + 2.0F);
  const float h2 = seedHash(puff.seed, salt + 3.0F);
  const float halfWidth = 0.5F * puff.width;
  const int bases = std::clamp(static_cast<int>(std::ceil(puff.width / 0.3F)), 3, puff.lobes / 2);
  if (j < bases) {
    const float along = (static_cast<float>(j) + 0.5F + ((h0 - 0.5F) * 0.6F)) / static_cast<float>(bases);
    const float r = 0.18F + (0.1F * h1);
    return {mix(-halfWidth + 0.25F, halfWidth - 0.25F, along), 0.6F * r, (h2 - 0.5F) * 0.3F, r};
  }
  const float x = (h0 - 0.5F) * (puff.width - 0.3F);
  const float top = puff.lift * cumulusTop(puff, x) * (0.85F + (0.15F * seedHash(puff.seed, salt + 4.0F)));
  const float r = mix(0.12F, 0.3F, h1) * (0.6F + (0.5F * top));
  // Most crown lobes reach the top; the rest fill the tower under it.
  const float y = mix(0.6F * r, std::max(0.6F * r, top - r), std::sqrt(seedHash(puff.seed, salt + 5.0F)));
  return {x, y, (h2 - 0.5F) * 0.6F * top, r};
}

struct Altocumulus {
  float width = 0.0F;
  float seed = 0.0F;
};

// Small flat cumulus side by side across it, each its own seeded place, height and size, its crown low.
Lobe altocumulusLobe(const Altocumulus &puff, int j) {
  constexpr int kCloudlets = 2;
  constexpr int kPer = kRecordSkyLobes / kCloudlets;
  constexpr float kCloudletWidth = 1.8F;
  constexpr float kCloudletLift = 0.75F;
  const int index = j / kPer;
  const auto cloudlet = static_cast<float>(index);
  const float own = puff.seed + (31.0F * cloudlet);
  const float slot = puff.width / static_cast<float>(kCloudlets);
  const float centre = ((((cloudlet + 0.5F) / static_cast<float>(kCloudlets)) - 0.5F) * puff.width) +
                       ((seedHash(own, 102.0F) - 0.5F) * 0.25F * slot);
  const float underside = 0.05F + (0.4F * seedHash(own, 103.0F));
  // The cloudlet's units: its width over kCloudletWidth, the same along, up and across.
  const float unit = slot * (0.6F + (0.5F * seedHash(own, 104.0F))) / kCloudletWidth;
  const Lobe lobe = cumulusLobe({.width = kCloudletWidth, .seed = own, .lobes = kPer, .lift = kCloudletLift}, j % kPer);
  return {centre + (lobe[0] * unit), underside + (lobe[1] * unit), lobe[2] * unit, lobe[3] * unit};
}

} // namespace

void SkyPuffLobes::append(const present::SkyScene &scene, std::vector<RecordOp> &ops) {
  const auto first = static_cast<std::uint32_t>(ops.size());
  for (RecordOp &op : ops) {
    if (static_cast<RecordOpKind>(op[kOpFlags] & kOpKindMask) == RecordOpKind::Sky) {
      op[kSkyLobes] = first;
    }
  }
  for (std::size_t i = 0; i < puffs_.size(); ++i) {
    Puff &puff = puffs_.at(i);
    const Shape shape{.kind = scene.puffs.at(i)[3], .width = scene.slots.at(i)[2], .seed = scene.slots.at(i)[3]};
    if (shape != puff.shape) {
      puff.shape = shape;
      for (int j = 0; j < kRecordSkyLobes; ++j) {
        const Lobe lobe =
            shape.kind == static_cast<float>(present::SkyScene::kCumulus)
                ? cumulusLobe({.width = shape.width, .seed = shape.seed, .lobes = kRecordSkyLobes, .lift = 1.0F}, j)
                : altocumulusLobe({.width = shape.width, .seed = shape.seed}, j);
        for (std::size_t c = 0; c < lobe.size(); ++c) {
          const std::size_t word = (static_cast<std::size_t>(j) * kLobeWords) + c;
          puff.words.at(word / kRecordOpWords).at(word % kRecordOpWords) = std::bit_cast<std::uint32_t>(lobe.at(c));
        }
      }
    }
    ops.insert(ops.end(), puff.words.begin(), puff.words.end());
  }
}

} // namespace psx::gpu
