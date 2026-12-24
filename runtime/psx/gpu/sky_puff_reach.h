// sky_puff_reach.h — the screen columns and rows each cloud puff of a present::SkyScene can show in, so a Sky op's
// pixel visits only the puffs its view ray may meet.
#pragma once

#include "frame_record.h"
#include "record_raster_setup.h"

namespace psx::gpu {

class SkyPuffReach {
public:
  // Marks in `bins` every puff of `scene` where `shade`'s view may meet the sphere record.frag's puffHit bounds it
  // with; marks already there stay, so a record's several shades share one set.
  static void mark(const present::SkyShade &shade, const present::SkyScene &scene, RecordSkyBins &bins);
};

} // namespace psx::gpu
