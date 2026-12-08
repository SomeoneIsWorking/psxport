#include "model_slots.h"

namespace psx::mods {

std::optional<ModelSlots::Slot> ModelSlots::find(Core &core, std::string_view name) const {
  for (Slot &slot : slots(core)) {
    if (slot.name == name) {
      return std::move(slot);
    }
  }
  return std::nullopt;
}

} // namespace psx::mods
