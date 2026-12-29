// visual_pack.h — VisualPack: the player's visual packs on disk, loaded while the Visual Packs setting is on (plan
// 0204).
//
// A pack is `<user data>/mods/<pack>/pack.json` beside its files:
//   {"textures": [{"upload": "<hash>", "bits": 4, "scale": 4, "indexed": true, "file": "textures/x.png"}],
//    "models": [{"slot": "tomba/part03", "source": "<hash>", "file": "models/tomba/part03.glb"}]}
// Textures become TextureReplacements art; models stand in for a title's ModelSlots slot while its guest geometry
// hashes to `source`. Nothing here is distributed: packs are made by the player's own tools from the player's disc.
#pragma once

#include "model_mesh.h"
#include "texture_replacements.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace psx::mods {

class VisualPack {
public:
  // Loads every pack under `userData`/mods when `enabled` turned on, drops what they added when it turned off. Runs at
  // commit, before `art` tracks the record.
  void sync(bool enabled, const std::optional<std::filesystem::path> &userData, present::TextureReplacements &art);
  // Whether a pack gave any art or model.
  [[nodiscard]] bool holdsAny() const {
    return !art_.empty() || !models_.empty();
  }
  // The mesh standing in for `slot` while its guest geometry hashes to `source`; null when none does.
  [[nodiscard]] const ModelMesh *model(std::string_view slot, std::uint64_t source) const;
  // A mesh for `slot` and `source` from a debug import, kept until the run ends whatever the setting.
  void importModel(std::string slot, std::uint64_t source, ModelMesh mesh);
  // Changes whenever the models change, so a title rebuilds what it made from them.
  [[nodiscard]] std::uint64_t generation() const {
    return generation_;
  }

private:
  struct Model {
    std::string slot;
    std::uint64_t source = 0;
    ModelMesh mesh;
    bool imported = false;
  };
  void load(const std::filesystem::path &mods, present::TextureReplacements &art);
  void loadPack(const std::filesystem::path &pack, present::TextureReplacements &art);

  bool enabled_ = false;
  std::vector<Model> models_;
  std::vector<present::TextureReplacements::Art> art_; // keys of the art the packs added
  std::uint64_t generation_ = 0;
};

} // namespace psx::mods
