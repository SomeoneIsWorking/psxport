// texture_verbs.h — the `tex` debug verbs over present::TextureReplacements (plan 0204): list the live uploads,
// export one as a PNG, import a PNG as its replacement. `indexed` in place of a CLUT exports or imports CLUT indices
// (red = index), drawn through the live CLUT.
#pragma once

#include "debug_commands.h"

namespace psx::debug {

class TextureVerbs {
public:
  static constexpr std::string_view kUsage =
      "tex list | tex export <hash> <4|8|15> <path> [clutX clutY|indexed] | tex import <hash> <4|8|15> <scale> "
      "<path> [clutX clutY|indexed]";
  static void run(const DebugCommands::Call &call);
};

} // namespace psx::debug
