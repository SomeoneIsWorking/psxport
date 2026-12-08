// model_slots.h — ModelSlots: the guest models a title lets a visual pack replace, by name (plan 0204).
#pragma once

#include "model_mesh.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class Core;

namespace psx::mods {

// A title subclass names each replaceable model ("tomba/part03") and the content hash of the guest geometry it now
// draws; a pack's mesh stands in for a slot only while that hash matches, so other geometry in the same place (another
// suit, another area's copy) draws as the guest's.
class ModelSlots {
public:
  struct Slot {
    std::string name;
    std::uint64_t source = 0;
    std::uint32_t triangles = 0; // the guest's, quads counted as two
  };
  virtual ~ModelSlots() = default;
  // The slots the guest draws now.
  [[nodiscard]] virtual std::vector<Slot> slots(Core &core) const = 0;
  // The guest's own model in `slot` as a mesh, with the tool data its records carry (a JSON object's text) in
  // `extras`; none when the slot is not drawn now.
  [[nodiscard]] virtual std::optional<ModelMesh> exportSlot(Core &core, std::string_view slot, std::string &extras) const = 0;
  // The slot named `name` now, none when the guest does not draw it.
  [[nodiscard]] std::optional<Slot> find(Core &core, std::string_view name) const;
};

} // namespace psx::mods
