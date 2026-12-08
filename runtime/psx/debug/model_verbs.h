// model_verbs.h — the `model` debug verbs over the title's mods::ModelSlots and the VisualPack (plan 0204): list the
// replaceable models, export one as glTF binary, import one as its replacement for this run.
#pragma once

#include "debug_commands.h"

namespace psx::debug {

class ModelVerbs {
public:
  static constexpr std::string_view kUsage = "model list | model export <slot> <path.glb> | model import <slot> <path.glb>";
  static void run(const DebugCommands::Call &call);
};

} // namespace psx::debug
