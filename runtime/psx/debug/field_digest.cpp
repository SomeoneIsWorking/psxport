#include "field_digest.h"

#include "game.h"
#include "content_hash.h"

#include <cstring>
#include <lucent/log.h>

namespace psx::diag {

void FieldDigest::recordField(const Game &game) {
  const std::uint64_t field = mFields++;
  if (!lucent::channel_on("fielddigest")) {
    return;
  }
  lucent::info("fielddigest",
               "field={} ticks={} boundary={} ram={:016x} i_stat={:x} i_mask={:x} pad={:04x}",
               field,
               game.timing.emulatedCpuTicks(),
               game.timing.displayBoundaryTicks(),
               platform::ContentHash::of(std::span<const std::uint8_t>(game.core.ram, sizeof game.core.ram)),
               game.hle.i_stat,
               game.hle.i_mask,
               game.pad.buttons);
}

} // namespace psx::diag
