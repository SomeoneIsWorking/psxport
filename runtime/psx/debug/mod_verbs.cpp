#include "mod_verbs.h"

#include "core.h"
#include "game.h"
#include "path_text.h"

#include <lucent/log.h>

#include <optional>
#include <string>
#include <string_view>

namespace psx::debug {

void ModVerbs::run(const DebugCommands::Call &call) {
  Game &game = *call.core.game;
  mods::PlayerMods &mods = game.playerMods;
  const std::string_view what = call.args.word(1);
  if (what == "restart") {
    game.session.requestRestart();
    call.reply("starting the game again");
    return;
  }
  if (what == "add") {
    mods.add(platform::pathOf(call.args.rest(2)));
  } else if (what == "first") {
    mods.putFirst(1);
  } else if (what == "flip") {
    const std::optional<std::uint32_t> entry = call.args.number(2);
    if (!entry || *entry >= mods.entries().size()) {
      call.reply("mods flip: no such mod (mods list)");
      return;
    }
    mods.flip(*entry);
  } else if (what != "list") {
    call.reply(lucent::format("usage: {}", kUsage));
    return;
  }
  if (!mods.trouble().empty()) {
    call.reply(mods.trouble());
  }
  int at = 0;
  for (const mods::PlayerMods::Entry &entry : mods.entries()) {
    call.reply(lucent::format("{} {}: {}{}{} {}",
                              at++,
                              entry.mod->title(),
                              entry.on ? "on" : "off",
                              entry.counts() ? ", counts" : "",
                              entry.waits() ? ", from the next start" : "",
                              entry.problem));
  }
}

} // namespace psx::debug
