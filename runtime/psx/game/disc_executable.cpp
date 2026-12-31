#include "disc_executable.h"

#include "game.h"
#include "title_selection.h"

namespace psx::game {

psx::cpu::PsxExeLoadResult loadDiscExecutable(Game &game, const psx::host::TitleIdentity &identity) {
  psx::host::SelectionResult selection = [&] {
    // The player's disc is what is judged; what mods change in the file is theirs.
    const psx::cd::Disc::Original plain(game.disc);
    return psx::host::selectDiscExecutable(game.disc, identity);
  }();
  if (!selection) {
    return {.detail = selection.detail};
  }
  game.playerMods.editFile(identity.discExecutablePath, selection.bytes);
  return psx::cpu::loadTopLevelPsxExe(game.core, selection.bytes, identity.serial);
}

} // namespace psx::game
