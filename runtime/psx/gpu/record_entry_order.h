// record_entry_order.h — the order RecordPlanner plans a record's entries in.
#pragma once

#include "depth_test.h"
#include "frame_record.h"

#include <cstdint>
#include <span>
#include <vector>

namespace psx::gpu {

// Whether the polygon a FlameShade claims tests depth (present::DepthOrder::Tested): every vertex at a known depth.
bool flameTests(const present::DrawPrimitive &primitive);

// The indices of `entries` in the order they are planned, into `order`: record order, but under `test` each tested
// FlameShade and the polygon it claims move after the last later polygon `test` writes depth with over the polygon's
// bounds, so a wall the slot order draws after the fire hides it only where the wall is nearer. What ends the search
// over those bounds: an opaque primitive that lies wholly nearer than the place the fire stands at, or at no known
// depth, a fill, copy, upload or recolour; and anywhere, a read-back declaration or a crop UI primitive. Empty when
// nothing moves.
void orderEntries(std::span<const present::RecordEntry> entries,
                  const present::DepthTest *test,
                  std::vector<std::uint32_t> &order);

} // namespace psx::gpu
