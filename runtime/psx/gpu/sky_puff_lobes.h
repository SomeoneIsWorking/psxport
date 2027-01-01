// sky_puff_lobes.h — the balls each cloud puff of a present::SkyScene is made of, worked out once a puff instead of in
// every pixel that meets one.
#pragma once

#include "frame_record.h"
#include "record_raster_setup.h"

#include <array>
#include <cstddef>
#include <vector>

namespace psx::gpu {

class SkyPuffLobes {
public:
  // Appends `scene`'s lobes to `ops` and names where they start in every Sky op (kSkyLobes): kRecordSkyLobes a puff,
  // each x along the puff, y up from its base, z across and the radius, in units of the puff's height, as float bits.
  void append(const present::SkyScene &scene, std::vector<RecordOp> &ops);

private:
  static constexpr std::size_t kLobeWords = 4;
  static constexpr std::size_t kOps = kRecordSkyLobes * kLobeWords / kRecordOpWords;
  static_assert(kOps * kRecordOpWords == kRecordSkyLobes * kLobeWords, "a puff's lobes fill whole ops");

  // What a puff's lobes follow from: its kind, its width over its height and its seed.
  struct Shape {
    float kind = 0.0F;
    float width = 0.0F;
    float seed = 0.0F;
    bool operator==(const Shape &) const = default;
  };
  struct Puff {
    Shape shape;
    std::array<RecordOp, kOps> words{};
  };
  std::array<Puff, present::SkyScene::kPuffs> puffs_{};
};

} // namespace psx::gpu
