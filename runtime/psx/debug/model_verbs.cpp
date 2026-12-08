#include "model_verbs.h"

#include "core.h"
#include "fs_util.h"
#include "game.h"
#include "model_slots.h"

#include <lucent/log.h>

#include <string>

namespace psx::debug {

void ModelVerbs::run(const DebugCommands::Call &call) {
  const mods::ModelSlots *slots = call.core.runtime.modelSlots(call.core);
  if (slots == nullptr) {
    call.reply("model: this title names no model slots");
    return;
  }
  const std::string_view what = call.args.word(1);
  if (what == "list") {
    const std::vector<mods::ModelSlots::Slot> all = slots->slots(call.core);
    call.reply(lucent::format("{} slot(s)", all.size()));
    for (const mods::ModelSlots::Slot &slot : all) {
      const bool replaced = call.core.game->visualPack.model(slot.name, slot.source) != nullptr;
      call.reply(lucent::format(
          "{} {:016X} {} triangles{}", slot.name, slot.source, slot.triangles, replaced ? " (replaced)" : ""));
    }
    return;
  }
  const std::string name(call.args.word(2));
  const std::string path = call.args.text(3);
  if ((what != "export" && what != "import") || name.empty() || path.empty()) {
    call.reply(lucent::format("usage: {}", kUsage));
    return;
  }
  const std::optional<mods::ModelSlots::Slot> slot = slots->find(call.core, name);
  if (!slot) {
    call.reply(lucent::format("model {}: no slot {} is drawn now (model list)", what, name));
    return;
  }
  std::string error;
  if (what == "export") {
    std::string extras;
    const std::optional<mods::ModelMesh> mesh = slots->exportSlot(call.core, name, extras);
    if (!mesh) {
      call.reply(lucent::format("model export: {} has no mesh now", name));
      return;
    }
    const std::vector<std::uint8_t> glb = mods::writeGlb(*mesh, extras);
    call.reply(Fs::writeFile(path, glb.data(), glb.size(), error)
                   ? lucent::format("model export {} {:016X} -> {} ({} triangles)",
                                    name,
                                    slot->source,
                                    path,
                                    mesh->indices.size() / 3u)
                   : lucent::format("model export: {}", error));
    return;
  }
  const std::optional<std::vector<std::uint8_t>> bytes = Fs::readFile(path, error);
  std::optional<mods::ModelMesh> mesh = bytes ? mods::readGlb(*bytes, error) : std::nullopt;
  if (!mesh) {
    call.reply(lucent::format("model import: {}: {}", path, error));
    return;
  }
  const std::size_t triangles = mesh->indices.size() / 3u;
  call.core.game->visualPack.importModel(name, slot->source, std::move(*mesh));
  call.reply(lucent::format("model import {} {:016X} <- {} ({} triangles)", name, slot->source, path, triangles));
}

} // namespace psx::debug
