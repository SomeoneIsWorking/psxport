// mod_verbs.h — the control channel's `mods` verbs over mods::PlayerMods (plan 0329).
#pragma once

#include "debug_commands.h"

namespace psx::debug {

struct ModVerbs {
  static constexpr const char *kUsage = "mods list | flip <n> | first | add <path> | restart";
  static void run(const DebugCommands::Call &call);
};

} // namespace psx::debug
