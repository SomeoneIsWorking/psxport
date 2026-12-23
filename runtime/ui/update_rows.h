// psx::ui::UpdateRows — the product's updates in the menu: the update row, the switch of the automatic check, the quiet
// line and what is new.
//
// A document authors them; in a build with no updates (Game::updates is null) all of it is hidden:
//   #updates                               their block, which holds the rows below
//   <select-button action="update">        what its value says it does: check, update, restart
//   <select-button toggle="update_check">  look for a newer version once a day
//   #update_details                        what is new, or why something failed
//   #update_notice                         one line outside the pages, only while there is a newer version
#pragma once

#include "menu_row.h"
#include "ui_component.h"

#include <array>
#include <memory>
#include <string_view>

class Game;

namespace psx::ui {

class UpdateRows : public Component {
public:
  static constexpr const char *kUpdate = "update";
  static constexpr const char *kCheck = "update_check";
  // What a document of a build with updates has to author beside the two rows.
  static constexpr std::array<const char *, 2> kElements{"update_notice", "update_details"};

  UpdateRows(Rml::Element *root, Game *game);

  void update() override;

  static bool knows(std::string_view id) {
    return id == kUpdate || id == kCheck;
  }
  static std::unique_ptr<RowBinding> bind(std::string_view id, Game *game);

private:
  Game *mGame;
  LiveText mNotice;
  LiveText mDetails;
};

} // namespace psx::ui
