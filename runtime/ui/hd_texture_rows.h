// psx::ui::HdTextureRows — the player's texture packs in the menu (psx::mods::HdTextures, plan 0319).
//
// A document authors one row, `<select-button toggle="visual_packs">`. In a document of pages it becomes the row into a
// page of its own; in one of tabs the rows follow it in its pane.
#pragma once

#include "menu_row.h"
#include "ui_component.h"

#include <memory>
#include <string_view>

class Game;

namespace psx::ui {

class HdTextureRows : public Component {
public:
  static constexpr const char *kSwitch = "visual_packs";

  // Writes the rows into `document`, before its panes are read.
  static void author(Rml::ElementDocument &document, bool pages);

  HdTextureRows(Rml::Element *root, Game *game);
  void update() override;

  static bool knows(std::string_view id);
  static std::unique_ptr<RowBinding> bind(std::string_view id, Game *game);

private:
  Game *mGame;
  LiveText mLines;
};

} // namespace psx::ui
