// psx::ui::PlayerModRows — the player's mods in the menu (psx::mods::PlayerMods, plan 0329).
//
// A document may author one row, `<select-button toggle="player_mods">`, where the page's row is to stand; without one
// it follows the texture packs' row. In a document of tabs the rows stand in that pane.
#pragma once

#include "menu_row.h"
#include "ui_component.h"

#include <memory>
#include <string_view>
#include <vector>

class Game;

namespace psx::ui {

class PlayerModRows : public Component {
public:
  // The row of the first mod of the list.
  static constexpr const char *kFirst = "player_mod_0";

  // Writes the rows into `document`, before its panes are read.
  static void author(Rml::ElementDocument &document, bool pages);

  PlayerModRows(Rml::Element *root, Game *game);
  void update() override;

  static bool knows(std::string_view id);
  static std::unique_ptr<RowBinding> bind(std::string_view id, Game *game);

private:
  Game *mGame;
  std::vector<LiveText> mNames; // by row
  LiveText mLines;
};

} // namespace psx::ui
